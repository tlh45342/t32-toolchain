# t32-as Makefile
#
# Builds:
#   t32-as[.exe]
#
# Linux/macOS:
#   make
#   make test
#   make install
#
# Windows with MinGW/GNU Make:
#   make
#   make test
#   make install
#
# Default installation:
#   Windows: %USERPROFILE%/.local/bin
#   Linux:   $(HOME)/.local/bin
#   macOS:   $(HOME)/.local/bin
#
# Installation location may be overridden:
#   make install PREFIX=/usr/local
#   make install BINDIR=/custom/bin

PROJECT := t32-as

SRC_DIR := src
BUILD_DIR := build

ifeq ($(OS),Windows_NT)
	CC := gcc
	EXEEXT := .exe

	PREFIX ?= $(USERPROFILE)/.local
	BINDIR ?= $(PREFIX)/bin

	PYTHON ?= python

	MKDIR_P = if not exist "$(subst /,\,$1)" mkdir "$(subst /,\,$1)"
	RM_RF = if exist "$(subst /,\,$1)" rmdir /S /Q "$(subst /,\,$1)"
	RM_FILE = if exist "$(subst /,\,$1)" del /F /Q "$(subst /,\,$1)"
	COPY_FILE = copy /Y "$(subst /,\,$1)" "$(subst /,\,$2)" >NUL
else
	CC ?= cc
	EXEEXT :=

	PREFIX ?= $(HOME)/.local
	BINDIR ?= $(PREFIX)/bin

	PYTHON ?= python3

	MKDIR_P = mkdir -p "$1"
	RM_RF = rm -rf "$1"
	RM_FILE = rm -f "$1"
	COPY_FILE = cp -f "$1" "$2"
endif

CPPFLAGS ?= -I$(SRC_DIR)/include
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2
LDFLAGS ?=
LDLIBS ?=

TARGET := $(PROJECT)$(EXEEXT)
OBJECT := $(BUILD_DIR)/t32-asm.o

all: $(TARGET)

$(TARGET): $(OBJECT)
	$(CC) $(LDFLAGS) $(OBJECT) $(LDLIBS) -o $@

$(OBJECT): $(SRC_DIR)/t32-asm.c $(SRC_DIR)/include/version.h
	@$(call MKDIR_P,$(BUILD_DIR))
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

test: $(TARGET)
	$(PYTHON) tests/run_tests.py

install:
	@$(call MKDIR_P,$(BINDIR))
	@$(call COPY_FILE,$(TARGET),$(BINDIR)/$(TARGET))
	@echo Installed $(TARGET) to $(BINDIR)

uninstall:
	@$(call RM_FILE,$(BINDIR)/$(TARGET))
	@echo Removed $(BINDIR)/$(TARGET)

clean:
	@$(call RM_RF,$(BUILD_DIR))
	@$(call RM_FILE,$(TARGET))
	@$(call RM_RF,tests/out)

rebuild: clean all

show-config:
	@echo Project:     $(PROJECT)
	@echo Compiler:    $(CC)
	@echo Target:      $(TARGET)
	@echo Prefix:      $(PREFIX)
	@echo Binary dir:  $(BINDIR)
	@echo Python:      $(PYTHON)
	@echo CPPFLAGS:    $(CPPFLAGS)
	@echo CFLAGS:      $(CFLAGS)
	@echo LDFLAGS:     $(LDFLAGS)
	@echo LDLIBS:      $(LDLIBS)

.PHONY: all test install uninstall clean rebuild show-config