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

$(BIN): $(SRCS) $(TESTS) $(wildcard ../src/*.h ../src/*.inc ../include/*.h check.h)
	$(CC) $(CFLAGS) $(SRCS) $(TESTS) -o $@

# Core rules: freestanding compile; besides calls between src/ files, only memset/memcpy
# may stay undefined (bzero too: Apple clang lowers memset(p, 0, n) to it).
strict:
	@mkdir -p $(OBJDIR)
	@set -e; for f in $(SRCS); do \
	  $(CC) $(CFLAGS) -ffreestanding -fno-builtin -fno-stack-protector -nostdlib -c $$f -o $(OBJDIR)/$$(basename $$f .c).o; \
	done; \
	nm -g $(OBJDIR)/*.o | awk 'NF == 3 && $$2 != "U" {print $$3}' | sed 's/^_//' > $(OBJDIR)/defined.txt; \
	printf "memset\nmemcpy\nbzero\n" >> $(OBJDIR)/defined.txt; \
	for o in $(OBJDIR)/*.o; do \
	  bad=$$(nm -u $$o | awk '{print $$NF}' | sed 's/^_//' | grep -vxF -f $(OBJDIR)/defined.txt || true); \
	  if [ -n "$$bad" ]; then echo "strict: $$o has undefined symbols:"; echo "$$bad"; exit 1; fi; \
	done
	@if grep -nwE 'float|double' ../src/*.c ../src/*.h ../src/*.inc; then echo "strict: floating point in src/"; exit 1; fi
	@echo "strict: ok"

clean:
	rm -rf $(BIN) $(OBJDIR)
