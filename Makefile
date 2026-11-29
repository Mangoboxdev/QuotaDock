CC      = gcc
WINDRES = windres
CFLAGS  = -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -finput-charset=UTF-8 -fexec-charset=UTF-8 $(EXTRA_CFLAGS)
LDFLAGS = -mwindows -municode -static-libgcc -s
LIBS    = -luser32 -lgdi32 -lgdiplus -lwinhttp -ladvapi32 -lshell32 -lcrypt32 -lole32 -lm

SRCS = src/main.c src/render.c src/svg_path.c src/providers.c src/http_win.c src/config.c src/util.c src/json_min.c src/deepseek_budget.c
HDRS = $(wildcard src/*.h)
OBJS = $(SRCS:src/%.c=build/%.o) build/app_res.o
TARGET = build/QuotaDock.exe
TEST_TARGET = build/tests/test_core.exe
TEST_OBJS = build/config.o build/json_min.o build/util.o build/svg_path.o build/render.o build/deepseek_budget.o

ifeq ($(strip $(shell echo $$0)),$$0)
  MKDIR_BUILD = @if not exist build mkdir build
  MKDIR_TESTS = @if not exist build\tests mkdir build\tests
  RM_BUILD    = @if exist build rmdir /s /q build
else
  MKDIR_BUILD = @mkdir -p build
  MKDIR_TESTS = @mkdir -p build/tests
  RM_BUILD    = @rm -rf build
endif

all: $(TARGET)

test: $(TEST_TARGET)
	./$(TEST_TARGET)

build:
	$(MKDIR_BUILD)

build/tests: | build
	$(MKDIR_TESTS)

assets/app.ico: assets/make_icon.py
	python assets/make_icon.py

build/%.o: src/%.c $(HDRS) | build
	$(CC) $(CFLAGS) -c $< -o $@

build/app_res.o: src/app.rc src/app.manifest assets/app.ico | build
	$(WINDRES) -i src/app.rc -o $@ -O coff

$(TARGET): $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) $(LIBS) -o $@

$(TEST_TARGET): tests/test_core.c $(TEST_OBJS) | build/tests
	$(CC) $(CFLAGS) $^ $(LIBS) -o $@

clean:
	$(RM_BUILD)

.PHONY: all test clean
