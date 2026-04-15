# ─────────────────────────────────────────────────────────────
# Makefile — Linux SDL2 NES 模拟器构建
# 用法：
#   make          # 编译
#   make run      # 编译并运行（需要在 linux/ 目录下有 test.nes）
#   make clean    # 清理
# ─────────────────────────────────────────────────────────────

TARGET  = nes_emu
SRCDIR  = ../src
LINDIR  = .

CC      = gcc
CXX     = g++

SDL_CFLAGS  := $(shell sdl2-config --cflags 2>/dev/null || echo "-I/usr/include/SDL2 -D_REENTRANT")
SDL_LDFLAGS := $(shell sdl2-config --libs   2>/dev/null || echo "-lSDL2")

# 编译选项
CFLAGS  = -O2 -Wall -Wno-unused-variable -Wno-unused-function \
          -Wno-unused-parameter -Wno-missing-field-initializers \
          -I$(SRCDIR) -I$(LINDIR) \
          $(SDL_CFLAGS) \
          -DLINUX_PORT \
          -include $(LINDIR)/linux_compat.h

CXXFLAGS = $(CFLAGS) -std=c++17

LDFLAGS  = $(SDL_LDFLAGS) -lm -lpthread

# ─── 源文件 ─────────────────────────────────────────────────
# 排除 ESP32 专用文件（osd.cpp, mem_shim.c）
EXCLUDE_SRC = $(SRCDIR)/osd.cpp \
              $(SRCDIR)/mem_shim.c

# 所有 .c 核心文件
CORE_C   = $(filter-out $(EXCLUDE_SRC), $(wildcard $(SRCDIR)/*.c))

# 所有 .cpp 核心文件（如有）
CORE_CPP = $(filter-out $(EXCLUDE_SRC), $(wildcard $(SRCDIR)/*.cpp))

# Linux 平台文件
LINUX_C   = $(LINDIR)/mem_shim_linux.c
LINUX_CPP = $(LINDIR)/osd_linux.cpp

ALL_SRC = $(CORE_C) $(CORE_CPP) $(LINUX_C) $(LINUX_CPP)

# 生成 .o 文件路径（放在 build/ 目录）
OBJDIR = build
OBJS   = $(patsubst $(SRCDIR)/%.c,  $(OBJDIR)/src_%.o,  $(CORE_C))   \
         $(patsubst $(SRCDIR)/%.cpp,$(OBJDIR)/src_%.o,  $(CORE_CPP)) \
         $(patsubst $(LINDIR)/%.c,  $(OBJDIR)/lin_%.o,  $(LINUX_C))  \
         $(patsubst $(LINDIR)/%.cpp,$(OBJDIR)/lin_%.o,  $(LINUX_CPP))

# ─── 规则 ──────────────────────────────────────────────────
.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) -o $@ $^ $(LDFLAGS)
	@echo "✓ Build OK: $(TARGET)"

# src/ 下的 .c
$(OBJDIR)/src_%.o: $(SRCDIR)/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@

# src/ 下的 .cpp
$(OBJDIR)/src_%.o: $(SRCDIR)/%.cpp | $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# linux/ 下的 .c
$(OBJDIR)/lin_%.o: $(LINDIR)/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@

# linux/ 下的 .cpp
$(OBJDIR)/lin_%.o: $(LINDIR)/%.cpp | $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJDIR):
	mkdir -p $(OBJDIR)

clean:
	rm -rf $(OBJDIR) $(TARGET)

# 快速测试：make run ROM=../tools/90tank.nes
ROM ?= ../tools/90tank.nes
run: all
	./$(TARGET) $(ROM)
