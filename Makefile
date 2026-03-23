CC := gcc
CFLAGS := -std=c11 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pthread -Iinclude
LDFLAGS := -pthread

BUILD_DIR := build
BIN_DIR := bin
TARGET := $(BIN_DIR)/kiosk-peripheral-manager

SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SRC))

.PHONY: all debug clean run test

all: $(TARGET)

debug: CFLAGS += -O0 -g3 -fsanitize=address,undefined
debug: LDFLAGS += -fsanitize=address,undefined
debug: $(TARGET)

$(TARGET): $(OBJ) | $(BIN_DIR)
	$(CC) $(OBJ) $(LDFLAGS) -o $@

$(BUILD_DIR)/%.o: src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

run: $(TARGET)
	./$(TARGET) -c config/kiosk.conf

test: all
	python3 -m unittest discover -s tests -v

clean:
	rm -rf $(BUILD_DIR) $(BIN_DIR)
