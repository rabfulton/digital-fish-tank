.PHONY: all wayland run test clean
all:
	cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build build
wayland:
	cmake -S . -B build-wayland -G Ninja -DCMAKE_BUILD_TYPE=Release -DTANK_WAYLAND_DESKTOP=ON
	cmake --build build-wayland
run: all
	./build/digital-fish-tank
test: all
	ctest --test-dir build --output-on-failure
clean:
	rm -rf build build-wayland
