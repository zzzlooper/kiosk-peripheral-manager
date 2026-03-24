CC := gcc
COMMON_CFLAGS := -std=c11 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pthread -Iinclude
COMMON_LDFLAGS := -pthread

BUILD_DIR := build/release
DEBUG_BUILD_DIR := build/debug
BIN_DIR := bin
TARGET := $(BIN_DIR)/kiosk-peripheral-manager
DEBUG_TARGET := $(BIN_DIR)/kiosk-peripheral-manager-debug

SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SRC))
DEBUG_OBJ := $(patsubst src/%.c,$(DEBUG_BUILD_DIR)/%.o,$(SRC))

.PHONY: all debug clean run test

all: $(TARGET)

debug: $(DEBUG_TARGET)

$(TARGET): $(OBJ) | $(BIN_DIR)
	$(CC) $(OBJ) $(COMMON_LDFLAGS) -o $@

$(BUILD_DIR)/%.o: src/%.c | $(BUILD_DIR)
	$(CC) $(COMMON_CFLAGS) -c $< -o $@

$(DEBUG_TARGET): $(DEBUG_OBJ) | $(BIN_DIR)
	$(CC) $(DEBUG_OBJ) $(COMMON_LDFLAGS) -fsanitize=address,undefined -o $@

$(DEBUG_BUILD_DIR)/%.o: src/%.c | $(DEBUG_BUILD_DIR)
	$(CC) $(COMMON_CFLAGS) -O0 -g3 -fsanitize=address,undefined -c $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(DEBUG_BUILD_DIR):
	mkdir -p $(DEBUG_BUILD_DIR)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

run: $(TARGET)
	./$(TARGET) -c config/kiosk.conf

test: all
	python3 -m unittest discover -s tests -v

clean:
	rm -rf build $(BIN_DIR)
