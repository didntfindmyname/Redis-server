.PHONY: all clean test

BUILD_DIR ?= build

all:
	cmake -S . -B $(BUILD_DIR)
	cmake --build $(BUILD_DIR)

test: all
	ctest --test-dir $(BUILD_DIR) --output-on-failure

clean:
	cmake -E rm -rf $(BUILD_DIR)
