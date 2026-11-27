# t32-cc Makefile
#
# Builds src/t32-cc.c and installs to the current user's local profile:
#   Windows: %USERPROFILE%/.local/bin
#   Linux:   $HOME/.local/bin
#   macOS:   $HOME/.local/bin

PROJECT   := t32-cc
VERSION   := 0.26.3
SRC_DIR   := src
BUILD_DIR := build
TEST_DIR  := tests
PYTHON    ?= python

ifeq ($(OS),Windows_NT)
    CC := gcc
    EXEEXT := .exe

    PREFIX ?= $(USERPROFILE)/.local
    BINDIR ?= $(PREFIX)/bin

    MKDIR_P = if not exist "$(subst /,\,$1)" mkdir "$(subst /,\,$1)"
    RM_RF = if exist "$(subst /,\,$1)" rmdir /S /Q "$(subst /,\,$1)"
    RM_FILE = if exist "$(subst /,\,$1)" del /F /Q "$(subst /,\,$1)"
    COPY_FILE = copy /Y "$(subst /,\,$1)" "$(subst /,\,$2)" >NUL
else
    CC ?= cc
    EXEEXT :=

    PREFIX ?= $(HOME)/.local
    BINDIR ?= $(PREFIX)/bin

    MKDIR_P = mkdir -p "$1"
    RM_RF = rm -rf "$1"
    RM_FILE = rm -f "$1"
    COPY_FILE = cp -f "$1" "$2"
endif

CPPFLAGS ?=
CFLAGS   ?= -std=c11 -Wall -Wextra -Wpedantic -O2
LDFLAGS  ?=
LDLIBS   ?=

TARGET := $(PROJECT)$(EXEEXT)
SOURCE := $(SRC_DIR)/t32-cc.c
OBJECT := $(BUILD_DIR)/t32-cc.o $(BUILD_DIR)/preprocess.o $(BUILD_DIR)/types.o $(BUILD_DIR)/symbols.o $(BUILD_DIR)/declarators.o

all: $(TARGET)

$(TARGET): $(OBJECT)
	$(CC) $(LDFLAGS) $(OBJECT) $(LDLIBS) -o $@

$(BUILD_DIR)/t32-cc.o: $(SOURCE) $(SRC_DIR)/preprocess.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) \
		-DT32CC_VERSION=\"$(VERSION)\" \
		-c $< -o $@

$(BUILD_DIR)/preprocess.o: $(SRC_DIR)/preprocess.c $(SRC_DIR)/preprocess.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/types.o: $(SRC_DIR)/types.c $(SRC_DIR)/types.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/test_types$(EXEEXT): $(TEST_DIR)/test_types.c $(SRC_DIR)/types.c $(SRC_DIR)/types.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) $(TEST_DIR)/test_types.c $(SRC_DIR)/types.c -o $@

$(BUILD_DIR)/symbols.o: $(SRC_DIR)/symbols.c $(SRC_DIR)/symbols.h $(SRC_DIR)/types.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/test_symbols$(EXEEXT): $(TEST_DIR)/test_symbols.c $(SRC_DIR)/symbols.c $(SRC_DIR)/symbols.h $(SRC_DIR)/types.c $(SRC_DIR)/types.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) $(TEST_DIR)/test_symbols.c $(SRC_DIR)/symbols.c $(SRC_DIR)/types.c -o $@

$(BUILD_DIR)/declarators.o: $(SRC_DIR)/declarators.c $(SRC_DIR)/declarators.h $(SRC_DIR)/types.h $(SRC_DIR)/symbols.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/test_declarators$(EXEEXT): $(TEST_DIR)/test_declarators.c $(SRC_DIR)/declarators.c $(SRC_DIR)/declarators.h $(SRC_DIR)/symbols.c $(SRC_DIR)/types.c
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) $(TEST_DIR)/test_declarators.c $(SRC_DIR)/declarators.c $(SRC_DIR)/symbols.c $(SRC_DIR)/types.c -o $@

test-declarators: $(BUILD_DIR)/test_declarators$(EXEEXT)
	./$(BUILD_DIR)/test_declarators$(EXEEXT)

test-symbols: $(BUILD_DIR)/test_symbols$(EXEEXT)
	./$(BUILD_DIR)/test_symbols$(EXEEXT)

test-types: $(BUILD_DIR)/test_types$(EXEEXT)
	./$(BUILD_DIR)/test_types$(EXEEXT)

test: $(TARGET) test-types test-symbols test-declarators
	$(PYTHON) $(TEST_DIR)/test_c01d_bridge.py ./$(TARGET)
	$(PYTHON) $(TEST_DIR)/run_tests.py ./$(TARGET)
	$(PYTHON) $(TEST_DIR)/test_preprocess.py ./$(TARGET)

test-preprocess: $(TARGET)
	$(PYTHON) $(TEST_DIR)/test_preprocess.py ./$(TARGET)

# C-01 characterization; expected failures are documented, not successes.
test-c01: $(TARGET)
	$(PYTHON) $(TEST_DIR)/test_c01_baseline.py ./$(TARGET)

install:
	@$(call MKDIR_P,$(BINDIR))
	@$(call COPY_FILE,$(TARGET),$(BINDIR)/$(TARGET))
	@echo Installed $(TARGET) to $(BINDIR)

uninstall:
	@$(call RM_FILE,$(BINDIR)/$(TARGET))
	@echo Removed $(BINDIR)/$(TARGET)

clean:
	@$(call RM_RF,$(BUILD_DIR))
	@$(call RM_RF,$(TEST_DIR)/build)
	@$(call RM_FILE,$(TARGET))

rebuild: clean all

show-config:
	@echo Project:     $(PROJECT)
	@echo Version:     $(VERSION)
	@echo Compiler:    $(CC)
	@echo Source:      $(SOURCE)
	@echo Object:      $(OBJECT)
	@echo Target:      $(TARGET)
	@echo Prefix:      $(PREFIX)
	@echo Binary dir:  $(BINDIR)
	@echo Python:      $(PYTHON)

.PHONY: all test test-types test-symbols test-declarators test-preprocess test-c01 install uninstall clean rebuild show-config
