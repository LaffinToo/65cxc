# ==============================================================================
# Makefile - 65cxc (Packet-Driven HLA Compiler & MOS 6502/65C02 Engine)
# ==============================================================================
# Build, test, and standalone release packaging (zero external tool dependencies)
# Targets:
#   all      - Build build/bin/cxc.exe (default)
#   test     - Run full 20-step standalone verification suite
#   dist     - Package source (-src-) and binary (-bin-) tarballs to ../release
#   dist-src - Package clean source archive only
#   dist-bin - Package platform binary archive with docs and MIT LICENSE
#   clean    - Remove build artifacts
# ==============================================================================

# --- Toolchain & Project Metadata ---------------------------------------------
CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -Wno-stringop-truncation -g -O2 -Iinclude
PROJECT = cxc
PKG_NAME = 65cxc

ifneq ($(MSYSTEM),)
  PLATFORM ?= $(shell echo $(MSYSTEM) | tr '[:upper:]' '[:lower:]')-x86_64
else ifeq ($(OS),Windows_NT)
  PLATFORM ?= win64
else
  PLATFORM ?= posix
endif
# --- Directories & Output Targets ---------------------------------------------
BUILD_DIR ?= build
BIN_DIR = $(BUILD_DIR)/bin
OBJ_DIR = $(BUILD_DIR)/obj
TEST_DIR = $(BUILD_DIR)/tests
RELEASE_DIR ?= ../release

TARGET = $(BIN_DIR)/cxc.exe
VERSION := $(shell awk -F'[=;#]' '/^[ \t]*version[ \t]*=/{gsub(/[ \t\r]/,"",$$2); print $$2; exit}' clcl.tini)

ifeq ($(OS),Windows_NT)
  PLATFORM ?= win64
else
  PLATFORM ?= posix
endif

# --- Sources & Object Mapping -------------------------------------------------
SRCS = src/main.c src/cxc_api.c src/cxc_codegen_lens.c src/cxc_lexer.c src/cxc_optimizer.c src/cxc_packet.c src/cxc_parser.c src/cxc_symbols.c src/cxc_vm.c src/cxc_target_6502.c

OBJS = $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(SRCS))

# --- Shell & Filesystem Helpers -----------------------------------------------
SHELL := sh.exe
MKDIR = mkdir -p $(1)
RM = rm -rf

# --- Build Rules --------------------------------------------------------------
all: $(TARGET)

$(TARGET): $(OBJS) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

$(OBJ_DIR)/%.o: src/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN_DIR):
	@$(call MKDIR,$@)

$(OBJ_DIR):
	@$(call MKDIR,$@)

$(TEST_DIR):
	@$(call MKDIR,$@)

$(RELEASE_DIR):
	@$(call MKDIR,$@)

clean:
	@$(RM) $(BUILD_DIR)

# --- Release Packaging Rules --------------------------------------------------
dist: dist-src dist-bin

dist-src: | $(RELEASE_DIR)
	tar --exclude='.git' --exclude='.fskit' --exclude='build' --exclude='*.o' --exclude='*.exe' -czf $(RELEASE_DIR)/$(PKG_NAME)-src-$(VERSION).tar.gz -C .. $(notdir $(CURDIR))

dist-bin: $(TARGET) | $(RELEASE_DIR)
	@$(RM) $(RELEASE_DIR)/$(PKG_NAME)-$(VERSION)-$(PLATFORM)
	@$(call MKDIR,$(RELEASE_DIR)/$(PKG_NAME)-$(VERSION)-$(PLATFORM)/bin)
	cp -f $(TARGET) $(RELEASE_DIR)/$(PKG_NAME)-$(VERSION)-$(PLATFORM)/bin/
	@if [ -f README.md ]; then cp -f README.md $(RELEASE_DIR)/$(PKG_NAME)-$(VERSION)-$(PLATFORM)/; fi
	@if [ -f CLCL.md ]; then cp -f CLCL.md $(RELEASE_DIR)/$(PKG_NAME)-$(VERSION)-$(PLATFORM)/; fi
	@if [ -f ../LICENSE ]; then cp -f ../LICENSE $(RELEASE_DIR)/$(PKG_NAME)-$(VERSION)-$(PLATFORM)/LICENSE; fi
	tar -czf $(RELEASE_DIR)/$(PKG_NAME)-bin-$(VERSION)-$(PLATFORM).tar.gz -C $(RELEASE_DIR) $(PKG_NAME)-$(VERSION)-$(PLATFORM)
	@$(RM) $(RELEASE_DIR)/$(PKG_NAME)-$(VERSION)-$(PLATFORM)

# --- Standalone Verification Suite --------------------------------------------
test: $(TARGET) | $(TEST_DIR)
	@echo "--- Test 1: Help screen ---"
	$(TARGET) --help
	@echo "--- Test 2: Two-pass resolution & a: address-of ---"
	$(TARGET) examples/test_2pass_and_adr.cxc --run
	@echo "--- Test 3: Selective @library linker ---"
	$(TARGET) examples/test_library.cxc --disasm
	@echo "--- Test 4: Direct 6502 Assembly Emission (.s) ---"
	$(TARGET) examples/hello_6502.cxc -o $(TEST_DIR)/hello.s
	@echo "--- Test 5: Direct 6502 Machine Code Binary Emission (.bin) ---"
	$(TARGET) examples/hello_6502.cxc -o $(TEST_DIR)/hello.bin
	@echo "--- Test 6: Self-Hosted Native Suite (cxc.cxc, cxco.cxc & cxci.cxc) ---"
	$(TARGET) apps/cxc.cxc -o $(TEST_DIR)/cxc.bin
	$(TARGET) apps/cxco.cxc -o $(TEST_DIR)/cxco.bin
	$(TARGET) apps/cxci.cxc -o $(TEST_DIR)/cxci.bin
	@echo "--- Test 7: CXB 16-Byte Container Emission (.cxb) ---"
	$(TARGET) examples/hello_6502.cxc -o $(TEST_DIR)/hello.cxb
	@echo "--- Test 8: 14K Hypervisor (apps/cxcmachine.cxc) ---"
	$(TARGET) apps/cxcmachine.cxc --run
	$(TARGET) apps/cxcmachine.cxc -o $(TEST_DIR)/cxcmachine.cxb
	@echo "--- Test 9: 12KB System ROM (apps/cxcrom.cxc) ---"
	$(TARGET) apps/cxcrom.cxc --rom --rom-size 12k -o $(TEST_DIR)/cxcrom.cxb
	@echo "--- Test 10: 1984 Text-Mode Tetris (examples/tetris.cxc) ---"
	$(TARGET) examples/tetris.cxc -o $(TEST_DIR)/tetris.cxb
	@echo "--- Test 11: 6502 Native Disassembler (apps/6502disa.cxc) ---"
	$(TARGET) apps/6502disa.cxc --run
	$(TARGET) apps/6502disa.cxc -o $(TEST_DIR)/6502disa.cxb
	@echo "--- Test 12: 6502 to CxC HLA Lifter (apps/asm2cxc.cxc) ---"
	$(TARGET) apps/asm2cxc.cxc --run
	$(TARGET) apps/asm2cxc.cxc -o $(TEST_DIR)/asm2cxc.cxb
	@echo "--- Test 13: Native Small-C Compiler (apps/cxc-c.cxc) ---"
	$(TARGET) apps/cxc-c.cxc --run
	$(TARGET) apps/cxc-c.cxc -o $(TEST_DIR)/cxc-c.cxb
	@echo "--- Test 14: Multi-Pass Optimizing Small-C Compiler (apps/cxc-oc.cxc) ---"
	$(TARGET) apps/cxc-oc.cxc --run
	$(TARGET) apps/cxc-oc.cxc -o $(TEST_DIR)/cxc-oc.cxb
	@echo "--- Test 15: Host Stream Disassembler Pipeline (tools/disa.cxc) ---"
	$(TARGET) examples/hello_6502.cxc -o $(TEST_DIR)/test_pipe.bin
	$(TARGET) tools/disa.cxc -o $(TEST_DIR)/disa.cxb
	@echo "--- Test 16: Host Stream HLA Lifter Pipeline (tools/lifter.cxc) ---"
	$(TARGET) tools/lifter.cxc -o $(TEST_DIR)/lifter.cxb
	@echo "--- Test 17: Host Stream Small-C Compiler (tools/cxc-c.cxc) ---"
	$(TARGET) tools/cxc-c.cxc -o $(TEST_DIR)/cxc-c-tool.cxb
	@echo "--- Test 18: Host Stream CxC Self-Hosted Compiler (tools/cxc.cxc) ---"
	$(TARGET) tools/cxc.cxc -o $(TEST_DIR)/cxc-tool.cxb
	@echo "--- Test 19: Signed Types & Pointer Dereference Semantics (examples/test_signed.cxc) ---"
	$(TARGET) examples/test_signed.cxc --run
	@echo "--- Test 20: Multi-Line String Literal Support (examples/test_multiline_string.cxc) ---"
	$(TARGET) examples/test_multiline_string.cxc --run
	$(TARGET) examples/test_multiline_string.cxc -o $(TEST_DIR)/multiline.s
	$(TARGET) examples/test_multiline_string.cxc -o $(TEST_DIR)/multiline.bin
	@echo "--- All standalone tests passed! ---"

.PHONY: all clean dist dist-src dist-bin test