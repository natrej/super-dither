#!/usr/bin/env python3
"""
super-dither photorealistic base-plate generator for --prompt mode.

Zero third-party dependencies (Python 3 standard library only; uses Pillow if installed
to normalize JPEG/WebP responses into 8-bit non-interlaced RGB PNG for image_loader.hpp).

Supported providers (auto-detected from environment):
  - Google Gemini API : GEMINI_API_KEY or GOOGLE_API_KEY
  - OpenAI Images API : OPENAI_API_KEY
  - Custom endpoint   : SUPER_DITHER_API_BASE (OpenAI-compatible /images/generations)
"""

import argparse
import base64
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request


PNG_SIG = b"\x89PNG\r\n\x1a\n"

GEMINI_DEFAULT_MODELS = [
    "gemini-nano-banana-2.1",
    "gemini-3.1-flash-image",
    "gemini-3.1-flash-lite-image",
    "gemini-3-pro-image",
    "gemini-3.1-flash-image-preview",
    "gemini-2.5-flash-image",
]


def enhance_prompt(subject: str, style: str, raw: bool) -> str:
    subject = subject.strip()
    if raw:
        return subject
    if style == "chiaroscuro":
        return (
            f"Hyper-photorealistic museum-grade black-and-white studio photograph of {subject}. "
            "Extreme Caravaggio chiaroscuro lighting: intense raking key light from the front-left "
            "illuminating crisp micro-textures, sculptural contours, and surface relief, with a subtle "
            "soft atmospheric glow behind the lit left silhouette, while deep shadows fall cleanly into "
            "pure pitch-black void. Shot on medium-format monochrome film, razor-sharp focus, "
            "ultra-high realism, no text, no watermarks, no borders."
        )
    if style == "color":
        return (
            f"Hyper-photorealistic museum-grade fine-art photograph of {subject}. "
            "Dramatic directional chiaroscuro lighting, rich natural colors, crisp micro-textures, "
            "deep shadow contrast, shot on medium-format film, razor-sharp focus, ultra-high realism, "
            "no text, no watermarks, no borders."
        )
    return (
        f"Hyper-photorealistic museum-grade high-contrast monochrome photograph of {subject}. "
        "Dramatic directional studio lighting with rich sculptural shadows, crisp fine surface "
        "micro-textures, strong subject-to-background separation, shot on medium-format black-and-white "
        "film, razor-sharp focus, ultra-high realism, no text, no watermarks, no borders."
    )


def http_post_json(url: str, headers: dict, payload: dict, timeout: int = 120) -> dict:
    body = json.dumps(payload).encode("utf-8")
    req = urllib.request.Request(url, data=body, headers=headers, method="POST")
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        err_body = ""
        try:
            err_body = e.read().decode("utf-8", errors="replace")
        except Exception:
            pass
        raise RuntimeError(f"HTTP {e.code} from {url}: {err_body[:400]}") from e
    except urllib.error.URLError as e:
        raise RuntimeError(f"Network error calling {url}: {e.reason}") from e


def generate_gemini(prompt: str, aspect: str, api_key: str, model_override: str | None) -> tuple[bytes, str]:
    models = [model_override] if model_override else list(GEMINI_DEFAULT_MODELS)
    last_err = None
    headers = {
        "Content-Type": "application/json",
        "x-goog-api-key": api_key,
    }

    for model in models:
        if model.startswith("imagen-"):
            url = f"https://generativelanguage.googleapis.com/v1beta/models/{model}:predict"
            payload = {
                "instances": [{"prompt": prompt}],
                "parameters": {"sampleCount": 1, "aspectRatio": aspect},
            }
            try:
                data = http_post_json(url, headers, payload)
                preds = data.get("predictions", [])
                if preds and "bytesBase64Encoded" in preds[0]:
                    return base64.b64decode(preds[0]["bytesBase64Encoded"]), model
                last_err = RuntimeError(f"No image returned by {model}: {str(data)[:300]}")
            except Exception as e:
                last_err = e
                continue
        else:
            url = f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent"
            payload = {
                "contents": [{"parts": [{"text": prompt}]}],
                "generationConfig": {
                    "responseModalities": ["IMAGE"],
                    "imageConfig": {"aspectRatio": aspect},
                },
            }
            try:
                data = http_post_json(url, headers, payload)
                for cand in data.get("candidates", []):
                    for part in cand.get("content", {}).get("parts", []):
                        inline = part.get("inlineData") or part.get("inline_data")
                        if inline and inline.get("data"):
                            return base64.b64decode(inline["data"]), model
                last_err = RuntimeError(f"No inline image data in response from {model}: {str(data)[:300]}")
            except Exception as e:
                last_err = e
                # If user explicitly picked a model, fail immediately instead of hiding their error
                if model_override:
                    break
                continue

    raise RuntimeError(f"Gemini image generation failed ({last_err})")


def aspect_to_openai_size(aspect: str) -> str:
    if aspect in ("3:4", "2:3", "9:16"):
        return "1024x1536"
    if aspect in ("4:3", "3:2", "16:9"):
        return "1536x1024"
    return "1024x1024"


def generate_openai(prompt: str, aspect: str, api_key: str, model_override: str | None) -> tuple[bytes, str]:
    base = os.environ.get("SUPER_DITHER_API_BASE", "https://api.openai.com/v1").rstrip("/")
    url = f"{base}/images/generations"
    model = model_override or "gpt-image-1"
    headers = {
        "Content-Type": "application/json",
        "Authorization": f"Bearer {api_key}",
    }
    payload = {
        "model": model,
        "prompt": prompt,
        "size": aspect_to_openai_size(aspect),
        "n": 1,
    }
    if model.startswith("dall-e"):
        payload["response_format"] = "b64_json"
        if payload["size"] == "1024x1536":
            payload["size"] = "1024x1792"
        elif payload["size"] == "1536x1024":
            payload["size"] = "1792x1024"

    data = http_post_json(url, headers, payload)
    items = data.get("data", [])
    if not items:
        raise RuntimeError(f"OpenAI returned no image data: {str(data)[:300]}")
    if "b64_json" in items[0]:
        return base64.b64decode(items[0]["b64_json"]), model
    if "url" in items[0]:
        with urllib.request.urlopen(items[0]["url"], timeout=120) as resp:
            return resp.read(), model
    raise RuntimeError("OpenAI response contained neither b64_json nor url")


def save_as_rgb_png(raw_bytes: bytes, output_path: str) -> None:
    out_dir = os.path.dirname(os.path.abspath(output_path))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)

    # Prefer Pillow to normalize any PNG/JPEG/WebP into guaranteed 8-bit non-interlaced RGB PNG
    try:
        from PIL import Image

        with Image.open(io.BytesIO(raw_bytes)) as im:
            im.convert("RGB").save(output_path, format="PNG")
            return
    except ImportError:
        pass

    # If already a PNG and Pillow is unavailable, write directly
    if raw_bytes.startswith(PNG_SIG):
        with open(output_path, "wb") as f:
            f.write(raw_bytes)
        return

    # Fallback converters (ffmpeg / ImageMagick) if API returned JPEG/WebP without Pillow installed
    with tempfile.NamedTemporaryFile(delete=False) as tf:
        tf.write(raw_bytes)
        tmp_in = tf.name
    try:
        if shutil.which("ffmpeg"):
            subprocess.run(
                ["ffmpeg", "-y", "-loglevel", "error", "-i", tmp_in, output_path],
                check=True,
            )
            return
        if shutil.which("convert"):
            subprocess.run(["convert", tmp_in, f"png24:{output_path}"], check=True)
            return
    finally:
        try:
            os.unlink(tmp_in)
        except OSError:
            pass

    raise RuntimeError(
        "API returned a non-PNG image (JPEG/WebP), and neither Pillow, ffmpeg, nor ImageMagick "
        "is installed to convert it to PNG. Install Pillow (`pip install pillow`)."
    )


def resolve_provider(requested: str) -> tuple[str, str]:
    gemini_key = os.environ.get("GEMINI_API_KEY") or os.environ.get("GOOGLE_API_KEY") or ""
    openai_key = os.environ.get("OPENAI_API_KEY") or ""

    if requested == "gemini":
        if not gemini_key:
            raise RuntimeError("Provider 'gemini' selected, but GEMINI_API_KEY (or GOOGLE_API_KEY) is not set.")
        return "gemini", gemini_key
    if requested == "openai":
        if not openai_key:
            raise RuntimeError("Provider 'openai' selected, but OPENAI_API_KEY is not set.")
        return "openai", openai_key

    # Auto-detect
    if gemini_key:
        return "gemini", gemini_key
    if openai_key:
        return "openai", openai_key

    raise RuntimeError(
        "No image generation API key found for --prompt mode.\n"
        "Set one of the following environment variables and re-run:\n"
        "  export GEMINI_API_KEY=\"your-google-ai-studio-key\"   # recommended\n"
        "  export OPENAI_API_KEY=\"your-openai-api-key\""
    )


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate photorealistic base PNG for super-dither --prompt")
    ap.add_argument("--prompt", required=True, help="Subject description")
    ap.add_argument("--output", required=True, help="Destination PNG path")
    ap.add_argument("--style", choices=["chiaroscuro", "monochrome", "color"], default="chiaroscuro")
    ap.add_argument("--aspect", default="3:4")
    ap.add_argument("--provider", choices=["auto", "gemini", "openai"], default="auto")
    ap.add_argument("--model", default=os.environ.get("SUPER_DITHER_MODEL", ""))
    ap.add_argument("--raw-prompt", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    full_prompt = enhance_prompt(args.prompt, args.style, args.raw_prompt)
    model_override = args.model.strip() or None

    if args.dry_run:
        print(f"provider={args.provider} aspect={args.aspect} style={args.style} model={model_override or 'auto'}")
        print(f"enhanced_prompt={full_prompt}")
        return 0

    try:
        provider, api_key = resolve_provider(args.provider)
        if provider == "gemini":
            raw_bytes, used_model = generate_gemini(full_prompt, args.aspect, api_key, model_override)
        else:
            raw_bytes, used_model = generate_openai(full_prompt, args.aspect, api_key, model_override)
        save_as_rgb_png(raw_bytes, args.output)
        print(f"  PromptGen  : provider={provider}, model={used_model}, aspect={args.aspect}", flush=True)
        return 0
    except Exception as e:
        print(f"Error: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
