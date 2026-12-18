.PHONY: all wayland profile-build run test clean
all:
	cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build build
wayland:
	cmake -S . -B build-wayland -G Ninja -DCMAKE_BUILD_TYPE=Release -DTANK_WAYLAND_DESKTOP=ON
	cmake --build build-wayland
profile-build:
	cmake -S . -B build-profile -G Ninja -DCMAKE_BUILD_TYPE=Release -DTANK_SHADER_DEBUG_INFO=ON
	cmake --build build-profile
run: all
	./build/digital-fish-tank
test: all
	ctest --test-dir build --output-on-failure
clean:
	rm -rf build build-wayland build-profile
