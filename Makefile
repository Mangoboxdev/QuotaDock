CC      = gcc
WINDRES = windres
CFLAGS  = -std=c11 -Os -Wall -Wextra -Wno-unused-parameter -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -finput-charset=UTF-8 -fexec-charset=UTF-8 $(EXTRA_CFLAGS)
LDFLAGS = -mwindows -municode -static -s
LIBS    = -luser32 -lgdi32 -lgdiplus -lwinhttp -ladvapi32 -lshell32 -lcrypt32 -lole32 -lm

SRCS = src/main.c src/render.c src/svg_path.c src/providers.c src/http_win.c src/config.c src/util.c src/json_min.c src/deepseek_budget.c src/language.c src/refresh.c src/quota_cache.c src/agy_cli.c
HDRS = $(wildcard src/*.h)
OBJS = $(SRCS:src/%.c=build/%.o) build/app_res.o
TARGET = build/QuotaDock.exe
TEST_TARGET = build/tests/test_core.exe
TEST_OBJS = build/config.o build/json_min.o build/util.o build/svg_path.o build/render.o build/deepseek_budget.o build/language.o build/http_win.o
AGY_TEST_TARGET = build/tests/test_antigravity.exe
AGY_TEST_OBJS = build/providers.o build/http_win.o build/json_min.o build/util.o build/deepseek_budget.o build/language.o build/refresh.o build/quota_cache.o build/config.o
AGY_TEST_WRAPS = -Wl,--wrap=http_win_send,--wrap=credman_read_utf8,--wrap=get_user_home_w,--wrap=now_unix_secs,--wrap=agy_cli_usage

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

test: $(TEST_TARGET) $(AGY_TEST_TARGET)
	./$(TEST_TARGET)
	./$(AGY_TEST_TARGET)

preview: build/tests/preview.exe
	./build/tests/preview.exe

build/tests/preview.exe: tests/preview.c $(TEST_OBJS) | build/tests
	$(CC) $(CFLAGS) $^ $(LIBS) -o $@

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
	$(CC) $(CFLAGS) $^ $(LIBS) -lws2_32 -o $@

$(AGY_TEST_TARGET): tests/test_antigravity.c $(AGY_TEST_OBJS) | build/tests
	$(CC) $(CFLAGS) $^ $(AGY_TEST_WRAPS) $(LIBS) -o $@

clean:
	$(RM_BUILD)

.PHONY: all test preview clean
