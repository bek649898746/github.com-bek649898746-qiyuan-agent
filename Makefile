# qiyuan-agent Makefile — 启元原生Agent壳构建
# seed=828 | gcc -O2 -Wall -Werror
# Usage: make | make clean | make rebuild

CC       = gcc
CFLAGS   = -O2 -Wall -Werror -I src
LDFLAGS  = -lwinhttp -lws2_32
SRCDIR   = src
TARGET   = qiyuan_agent.exe

SRC      = $(wildcard $(SRCDIR)/*.c)
OBJ      = $(patsubst $(SRCDIR)/%.c, $(SRCDIR)/%.o, $(SRC))

.PHONY: all clean rebuild run help

all: $(TARGET)
	@echo [OK] $(TARGET) built

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo [OK] $(TARGET) linked

$(SRCDIR)/%.o: $(SRCDIR)/%.c $(SRCDIR)/qiyuan_agent.h
	$(CC) $(CFLAGS) -c -o $@ $<
	@echo [CC] $<

clean:
	del /q $(SRCDIR)\*.o 2>nul
	del /q $(TARGET) 2>nul
	@echo [OK] cleaned

rebuild: clean all

run: $(TARGET)
	$(TARGET)

help:
	@echo qiyuan-agent Makefile — seed=828
	@echo   make        编译Agent
	@echo   make clean  清理
	@echo   make rebuild 全量重编
	@echo   make run    编译后运行
