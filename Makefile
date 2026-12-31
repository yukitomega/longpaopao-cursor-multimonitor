# LongPaopao Cursor - GNU Makefile (MinGW-w64 / MSYS2 / Clang / Linux cross-compile)
# Usage:
#   make              # Build both Desktop GUI (.exe) and CLI (.exe)
#   make desktop      # Build Desktop GUI binary only
#   make cli          # Build CLI / benchmark / preview binary only
#   make benchmark    # Build & run 100% / 150% DPI & Sleep render benchmark (Windows)
#   make preview      # Build & generate 12-tile preview sheet (Windows)
#   make clean        # Remove Makefile build artifacts (preserves preferences.ini!)

# GNU Make sets built-in default CXX=g++; check $(origin CXX) so Linux cross-compilation works out of the box
ifeq ($(OS),Windows_NT)
  ifeq ($(origin CXX),default)
    CXX := g++
  endif
  WINDRES ?= windres
else
  ifeq ($(origin CXX),default)
    CXX := x86_64-w64-mingw32-g++
  endif
  WINDRES ?= x86_64-w64-mingw32-windres
endif

# Distinguish POSIX shell (Linux / MSYS2 / Git Bash) from cmd.exe
ifneq ($(findstring sh,$(SHELL)),)
  MKDIR_P = mkdir -p $(BUILD_DIR)
  RM_F    = rm -f
else ifeq ($(OS),Windows_NT)
  MKDIR_P = if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)
  RM_F    = del /f /q
else
  MKDIR_P = mkdir -p $(BUILD_DIR)
  RM_F    = rm -f
endif

BUILD_DIR   := build
SRC         := src/main.cpp
HEADERS     := $(wildcard src/*.h)
RC_FILE     := res/shubean.rc
RES_OBJ     := $(BUILD_DIR)/shubean.res.o
DESKTOP_EXE := $(BUILD_DIR)/ShuBeanCursorDesktop.exe
CLI_EXE     := $(BUILD_DIR)/ShuBeanCursor.exe
PREVIEW_PNG := $(BUILD_DIR)/preview_sheet.png

CXXFLAGS ?= -std=c++20 -O3 -ffast-math -mavx2 -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += -Isrc -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DUNICODE -D_UNICODE

ifneq ($(findstring clang,$(CXX)),)
  # Clang handles UTF-8 sources by default and may use libc++ (LLVM-MinGW)
  LDFLAGS ?= -static -Wl,--gc-sections -s
else
  # GCC on Win64: enforce UTF-8; avoid 32-byte aligned AVX stack spills (GCC bug 54412, binutils 2.38+)
  CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
  UNALIGNED_VEC_FLAG ?= -Wa,-muse-unaligned-vector-move
  CXXFLAGS += $(UNALIGNED_VEC_FLAG)
  LDFLAGS  ?= -static -static-libgcc -static-libstdc++ -Wl,--gc-sections -s
endif

BASE_LDLIBS := -luser32 -lgdi32 -lshell32 -lwinmm -ldwmapi -ladvapi32
CLI_LDLIBS  := $(BASE_LDLIBS) -lpsapi

.PHONY: all desktop cli benchmark preview clean

all: $(DESKTOP_EXE) $(CLI_EXE)

desktop: $(DESKTOP_EXE)

cli: $(CLI_EXE)

$(BUILD_DIR):
	$(MKDIR_P)

$(RES_OBJ): $(RC_FILE) res/shubean.ico | $(BUILD_DIR)
	$(WINDRES) -c 65001 -O coff $(RC_FILE) -o $@

$(DESKTOP_EXE): $(SRC) $(HEADERS) $(RES_OBJ) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) -DSHUBEAN_DESKTOP_ONLY $(CXXFLAGS) -mwindows $(SRC) $(RES_OBJ) -o $@ $(LDFLAGS) $(BASE_LDLIBS)

$(CLI_EXE): $(SRC) $(HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(SRC) -o $@ $(LDFLAGS) $(CLI_LDLIBS)

benchmark: $(CLI_EXE)
	./$(CLI_EXE) --benchmark

preview: $(CLI_EXE)
	./$(CLI_EXE) --preview-sheet $(PREVIEW_PNG)

clean:
	$(RM_F) $(DESKTOP_EXE) $(CLI_EXE) $(RES_OBJ) $(PREVIEW_PNG)
