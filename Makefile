# jumpring build (GNU make).
#
#   make                      debug build:   build/debug/jumpring
#   make release              release build: build/release/jumpring
#   make test                 build and run the doctest suite
#   make compdb               write compile_commands.json for clangd/clang-tidy
#   make install [SHORT=jr]   install jumpring plus a short link to it
#   make uninstall [SHORT=jr]
#   make clean
#
# Extra flags go in CXXFLAGS and LDFLAGS (CI passes CXXFLAGS=-Werror).

# --- Sources ---------------------------------------------------------------

# Recursive wildcard: $(call rwildcard,dir,*.cpp). Pure make, so it works
# under cmd.exe, which has no find(1).
rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$d,$2) \
              $(filter $(subst *,%,$2),$d))

SRC      := $(call rwildcard,src,*.cpp)
APP_MAIN := src/main.cpp
LIB_SRC  := $(filter-out $(APP_MAIN),$(SRC))
TEST_SRC := $(call rwildcard,tests,*.cpp)

# --- Flags -----------------------------------------------------------------

COMMON        := -std=c++20 -Wall -Wextra -Wpedantic -Wshadow -Wconversion \
                 -Isrc -isystem third_party
DEBUG_FLAGS   := -O0 -g
RELEASE_FLAGS := -O2 -DNDEBUG

# --- Platform --------------------------------------------------------------

# On Windows, recipes run in cmd.exe on every machine, whether make was
# started from PowerShell, Emacs or Git Bash. Otherwise make picks sh.exe
# when one happens to be on PATH, and the recipes would differ per shell.
ifeq ($(OS),Windows_NT)
  SHELL          := cmd.exe
  EXE            := .exe
  # Link the MinGW runtime in, so jumpring.exe runs without its DLLs on PATH.
  PLATFORM_LDFLAGS := -static
  # LLVM's Windows clang targets MSVC by default; clangd must see MinGW's
  # headers and flags, as the g++ build does.
  COMPDB_TARGET  := --target=x86_64-w64-mingw32
  PREFIX         ?= $(subst \,/,$(USERPROFILE))/.local
  NULL_DEVICE    := nul
  native          = $(subst /,\,$1)
  # With -j, another job can create the directory between the check and the
  # mkdir, which then fails. That's fine as long as the directory exists.
  mkdir_p         = if not exist "$(call native,$1)" \
                      mkdir "$(call native,$1)" 2>nul || \
                      if not exist "$(call native,$1)\" exit 1
  rm_f            = if exist "$(call native,$1)" del /q "$(call native,$1)"
  rm_rf           = if exist "$(call native,$1)" rmdir /s /q "$(call native,$1)"
  copy            = copy /y "$(call native,$1)" "$(call native,$2)" >nul
  # Hardlink $2 to $1: symlinks need admin rights or developer mode.
  link            = mklink /h "$(call native,$2)" "$(call native,$1)" >nul
else
  EXE            :=
  PLATFORM_LDFLAGS :=
  COMPDB_TARGET  :=
  PREFIX         ?= $(HOME)/.local
  NULL_DEVICE    := /dev/null
  native          = $1
  mkdir_p         = mkdir -p "$1"
  rm_f            = rm -f "$1"
  rm_rf           = rm -rf "$1"
  copy            = cp "$1" "$2"
  link            = ln -s "$(notdir $1)" "$2"
endif

BINDIR ?= $(PREFIX)/bin
SHORT  ?= jr

# --- Outputs ---------------------------------------------------------------

DEBUG_DIR   := build/debug
RELEASE_DIR := build/release

DEBUG_BIN   := $(DEBUG_DIR)/jumpring$(EXE)
RELEASE_BIN := $(RELEASE_DIR)/jumpring$(EXE)
TEST_BIN    := $(DEBUG_DIR)/jumpring_tests$(EXE)

objs = $(patsubst %.cpp,$1/obj/%.o,$2)
DEBUG_OBJ     := $(call objs,$(DEBUG_DIR),$(SRC))
RELEASE_OBJ   := $(call objs,$(RELEASE_DIR),$(SRC))
TEST_OBJ      := $(call objs,$(DEBUG_DIR),$(TEST_SRC))
LIB_DEBUG_OBJ := $(call objs,$(DEBUG_DIR),$(LIB_SRC))

# A link reruns only when an object is newer than the program, so removing
# a source file wouldn't relink: a deleted test would live on in the old
# test binary. Each program therefore also depends on a file listing its
# objects, rewritten (here, while make reads this file) only when the list
# changes. $(call update_list,file,objects)
differ      = $(filter-out $1,$2)$(filter-out $2,$1)
update_list = $(if $(call differ,$(file <$1),$2),$(file >$1,$2))
$(shell $(call mkdir_p,$(DEBUG_DIR)))
$(shell $(call mkdir_p,$(RELEASE_DIR)))
$(call update_list,$(DEBUG_DIR)/jumpring.objs,$(DEBUG_OBJ))
$(call update_list,$(RELEASE_DIR)/jumpring.objs,$(RELEASE_OBJ))
$(call update_list,$(DEBUG_DIR)/jumpring_tests.objs,$(TEST_OBJ) $(LIB_DEBUG_OBJ))

# --- Version ---------------------------------------------------------------

# What jr --version prints: the last tag, if there is one, and the commit, with
# "-dirty" after it if tracked files have uncommitted changes. "unknown" if git
# can't tell, as in a source archive.
VERSION := $(or $(shell git describe --tags --always --dirty \
             2>$(NULL_DEVICE)),unknown)

# Rewritten only when the version changes, like the object lists above.
VERSION_FILE := build/version.txt
$(call update_list,$(VERSION_FILE),$(VERSION))

# --- Targets ---------------------------------------------------------------

.PHONY: all debug release test compdb install uninstall clean

all: debug
debug: $(DEBUG_BIN)
release: $(RELEASE_BIN)

test: $(TEST_BIN)
	$(call native,$(TEST_BIN))

# $(filter %.o,$^): every prerequisite but the .objs list file.
$(DEBUG_BIN): $(DEBUG_OBJ) $(DEBUG_DIR)/jumpring.objs
	$(CXX) $(filter %.o,$^) $(PLATFORM_LDFLAGS) $(LDFLAGS) -o $@

$(RELEASE_BIN): $(RELEASE_OBJ) $(RELEASE_DIR)/jumpring.objs
	$(CXX) $(filter %.o,$^) $(PLATFORM_LDFLAGS) $(LDFLAGS) -o $@

# The tests link everything but main.cpp; doctest supplies main().
$(TEST_BIN): $(TEST_OBJ) $(LIB_DEBUG_OBJ) $(DEBUG_DIR)/jumpring_tests.objs
	$(CXX) $(filter %.o,$^) $(PLATFORM_LDFLAGS) $(LDFLAGS) -o $@

$(DEBUG_DIR)/obj/%.o: %.cpp
	@$(call mkdir_p,$(@D))
	$(CXX) $(COMMON) $(DEBUG_FLAGS) $(CXXFLAGS) $(VERSION_FLAG) -MMD -MP -c $< -o $@

$(RELEASE_DIR)/obj/%.o: %.cpp
	@$(call mkdir_p,$(@D))
	$(CXX) $(COMMON) $(RELEASE_FLAGS) $(CXXFLAGS) $(VERSION_FLAG) -MMD -MP -c $< -o $@

# Only main.cpp gets the version, so a new commit recompiles nothing else. The
# backslashes keep the quotes: both sh and cmd.exe pass "..." on to g++.
MAIN_OBJ := $(call objs,$(DEBUG_DIR),$(APP_MAIN)) \
            $(call objs,$(RELEASE_DIR),$(APP_MAIN))
$(MAIN_OBJ): $(VERSION_FILE)
$(MAIN_OBJ): VERSION_FLAG = -DJUMPRING_VERSION=\"$(VERSION)\"

-include $(DEBUG_OBJ:.o=.d) $(RELEASE_OBJ:.o=.d) $(TEST_OBJ:.o=.d)

# --- compile_commands.json -------------------------------------------------

# Written by make from the debug build's own flags, so it can't drift from
# the build, and needs no compile pass. Assumes no spaces in the checkout's
# path or in flags (each word becomes one JSON string).
EMPTY :=
SPACE := $(EMPTY) $(EMPTY)
COMMA := ,
define NEWLINE


endef
json_list    = $(subst $(SPACE),$(COMMA),$(patsubst %,"%",$(strip $1)))
compdb_entry = {"directory":"$(CURDIR)","file":"$1","arguments":[$(call \
  json_list,clang++ $(COMPDB_TARGET) $(COMMON) $(DEBUG_FLAGS) -c $1)]}
COMPDB_ENTRIES = $(foreach f,$(SRC) $(TEST_SRC),$(call compdb_entry,$f))

compdb:
	$(file >compile_commands.json,[$(subst } {,}$(COMMA)$(NEWLINE){,$(strip \
	  $(COMPDB_ENTRIES)))]$(NEWLINE))
	@echo wrote compile_commands.json

# --- Install ---------------------------------------------------------------

# The short link is always recreated: on Windows it's a hardlink, which
# would keep pointing at the old binary once a new one is copied in.
install: release
	@$(call mkdir_p,$(BINDIR))
	@$(call rm_f,$(BINDIR)/$(SHORT)$(EXE))
	@$(call rm_f,$(BINDIR)/jumpring$(EXE))
	$(call copy,$(RELEASE_BIN),$(BINDIR)/jumpring$(EXE))
	$(call link,$(BINDIR)/jumpring$(EXE),$(BINDIR)/$(SHORT)$(EXE))

uninstall:
	$(call rm_f,$(BINDIR)/$(SHORT)$(EXE))
	$(call rm_f,$(BINDIR)/jumpring$(EXE))

clean:
	@$(call rm_rf,build)
