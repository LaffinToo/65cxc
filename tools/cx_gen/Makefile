# ==============================================================================
# cx_gen Hash Generator App Makefile
# ==============================================================================

CC       ?= gcc
CFLAGS   ?= -std=c99 -Wall -Wextra -O2
BIN_DIR  ?= build/bin
OBJ_DIR  ?= build/obj
EXE_EXT  ?= .exe

MKDIR_P ?= mkdir -p
RM_F    ?= rm -rf

OBJ_DIR_APP := $(OBJ_DIR)/apps/cx_gen
INCLUDES = -Iinclude

SRCS = src/main.c src/cx_gen.c
OBJS = $(patsubst src/%.c, $(OBJ_DIR_APP)/%.o, $(SRCS))
TARGET      = $(BIN_DIR)/cx_gen$(EXE_EXT)
ALIAS       = $(BIN_DIR)/genhashes$(EXE_EXT)
TEST_TARGET = $(BIN_DIR)/test_cx_gen$(EXE_EXT)

.PHONY: all clean test

all: $(TARGET) $(ALIAS) $(TEST_TARGET)

$(OBJ_DIR_APP)/%.o: src/%.c
	@$(MKDIR_P) $(OBJ_DIR_APP)
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

$(TARGET): $(OBJS)
	@$(MKDIR_P) $(BIN_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(OBJS)

$(ALIAS): $(TARGET)
	cp -f $(TARGET) $(ALIAS)

$(TEST_TARGET): tests/test_cx_gen.c $(filter-out $(OBJ_DIR_APP)/main.o, $(OBJS))
	@$(MKDIR_P) $(BIN_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^

test: $(TEST_TARGET)
	@echo "--- Running cx_gen test suite ---"
	$(TEST_TARGET)
	@echo "--- cx_gen tests passed! ---"

clean:
	$(RM_F) $(BIN_DIR) $(OBJ_DIR) .test_app.defaults .test_config.h
