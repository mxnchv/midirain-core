CC      ?= cc
CFLAGS  := -std=c11 -O1 -Wall -Wextra -Werror -Wconversion -I../include -I../src
SRCS    := $(wildcard ../src/*.c)
TESTS   := $(wildcard *.c)
BIN     := test_bin
OBJDIR  := obj

.PHONY: all test strict clean
all: test

test: $(BIN)
	./$(BIN)

$(BIN): $(SRCS) $(TESTS) $(wildcard ../src/*.h ../include/*.h check.h)
	$(CC) $(CFLAGS) $(SRCS) $(TESTS) -o $@

# Core rules: freestanding compile, only memset/memcpy may stay undefined.
strict:
	@mkdir -p $(OBJDIR)
	@set -e; for f in $(SRCS); do \
	  o=$(OBJDIR)/$$(basename $$f .c).o; \
	  $(CC) $(CFLAGS) -ffreestanding -fno-builtin -nostdlib -c $$f -o $$o; \
	  bad=$$(nm -u $$o | awk '{print $$NF}' | sed 's/^_//' | grep -vx -e memset -e memcpy || true); \
	  if [ -n "$$bad" ]; then echo "strict: $$f has undefined symbols:"; echo "$$bad"; exit 1; fi; \
	done
	@echo "strict: ok"

clean:
	rm -rf $(BIN) $(OBJDIR)
