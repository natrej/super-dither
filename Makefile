CXX := g++
CXXFLAGS := -std=c++20 -O3 -march=native -fopenmp -Wall -Wextra -Wpedantic
LDFLAGS := -lz -fopenmp

TARGET := super-dither
SRC := src/main.cpp
HEADERS := src/math3d.hpp src/scene.hpp src/mesh_primitives.hpp src/renderer.hpp \
           src/dither.hpp src/png_writer.hpp src/gif_writer.hpp src/obj_loader.hpp \
           src/image_loader.hpp src/prompt_gen.hpp \
           src/scenes/flower_scene.hpp src/scenes/hell_scene.hpp \
           src/scenes/moon_sea_scene.hpp src/scenes/dungeon_skeleton_scene.hpp

.PHONY: all clean examples

all: $(TARGET)

$(TARGET): $(SRC) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

examples: $(TARGET)
	mkdir -p examples
	./$(TARGET) --scene flower -o examples/flower_ink_atkinson_300dpi.png --dither atkinson --palette ink --dpi 300 --dot-scale 2
	./$(TARGET) --scene flower -o examples/flower_risograph_jjn_300dpi.png --dither jjn --palette risograph --dpi 300 --dot-scale 2
	./$(TARGET) --scene flower -o examples/flower_noir_atkinson_300dpi.png --dither atkinson --palette noir --dpi 300 --dot-scale 2
	./$(TARGET) --scene hell -o examples/hell_brimstone_jjn_300dpi.png --dither jjn --palette brimstone --dpi 300 --dot-scale 2
	./$(TARGET) --scene hell -o examples/hell_etching_atkinson_300dpi.png --dither atkinson --palette etching --dpi 300 --dot-scale 2
	./$(TARGET) --scene hell -o examples/hell_obsidian_atkinson_300dpi.png --dither atkinson --palette obsidian --dpi 300 --dot-scale 2
	./$(TARGET) --scene moon -o examples/moon_cobalt_atkinson_300dpi.png --dither atkinson --palette cobalt --dpi 300 --dot-scale 2
	./$(TARGET) --scene moon -o examples/moon_moonlight_jjn_300dpi.png --dither jjn --palette moonlight --dpi 300 --dot-scale 2
	./$(TARGET) --scene moon -o examples/moon_obsidian_atkinson_300dpi.png --dither atkinson --palette obsidian --dpi 300 --dot-scale 2
	./$(TARGET) --scene dungeon -o examples/dungeon_etching_atkinson_300dpi.png --dither atkinson --palette etching --dpi 300 --dot-scale 2
	./$(TARGET) --scene dungeon -o examples/dungeon_brimstone_jjn_300dpi.png --dither jjn --palette brimstone --dpi 300 --dot-scale 2
	./$(TARGET) --scene dungeon -o examples/dungeon_obsidian_atkinson_300dpi.png --dither atkinson --palette obsidian --dpi 300 --dot-scale 2
	./$(TARGET) --image assets/dungeon_skeleton_photo.png -o examples/dungeon_marathon_modulation_300dpi.png --dither modulation --palette marathon --no-border --dpi 300 --dot-scale 2

clean:
	rm -f $(TARGET)
