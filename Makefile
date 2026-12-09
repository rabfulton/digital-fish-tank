.PHONY: all run test clean
all:
	cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build build
run: all
	./build/digital-fish-tank
test: all
	ctest --test-dir build --output-on-failure
clean:
	rm -rf build
