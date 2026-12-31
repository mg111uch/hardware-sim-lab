CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -pedantic -O2 -g

VM_SRCS := vm.c cpu/cpu.c memory/memory.c filesystem/filesystem.c \
           traps/traps.c
OBJS    := $(VM_SRCS:.c=.o)

.PHONY: all clean

all: vm build/assembler

vm: $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -o $@

build/assembler: assembler/assembler.c cpu/cpu.h memory/memory.h os_strings.h
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ assembler/assembler.c

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) vm
	rm -rf build
