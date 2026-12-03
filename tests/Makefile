CC      ?= cc
CFLAGS  := -std=c11 -O1 -Wall -Wextra -Werror -Wconversion -I../include -I../src
SRCS    := $(wildcard ../src/*.c)
TESTS   := $(filter-out dump_frames.c,$(wildcard *.c))
BIN     := test_bin
OBJDIR  := obj

.PHONY: all test test-host test-fm1 strict frames clean
all: test test-host test-fm1

test: $(BIN)
	./$(BIN)

$(BIN): $(SRCS) $(TESTS) $(wildcard ../src/*.h ../src/*.inc ../include/*.h check.h)
	$(CC) $(CFLAGS) $(SRCS) $(TESTS) -o $@

# The same tests with MR_HOST_FONT: no Jost, the host's 5 x 7 font (host_font.c).
test-host: $(SRCS) $(TESTS) $(wildcard ../src/*.h ../src/*.inc ../include/*.h check.h)
	$(CC) $(CFLAGS) -DMR_HOST_FONT $(SRCS) $(TESTS) -o $(BIN)_host
	./$(BIN)_host

# The FM1 build: host font, no Held mode, no floor glow.
test-fm1: $(SRCS) $(TESTS) $(wildcard ../src/*.h ../src/*.inc ../include/*.h check.h)
	$(CC) $(CFLAGS) -DMR_HOST_FONT -DMR_NO_HELD -DMR_NO_GLOW $(SRCS) $(TESTS) -o $(BIN)_fm1
	./$(BIN)_fm1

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

# Dev tool: renders the three pages into out/page{0,1,2}.ppm (see tools/ppm2png.py).
frames: $(SRCS) dump_frames.c
	@mkdir -p out
	$(CC) $(CFLAGS) $(SRCS) dump_frames.c -o out/dump_frames
	./out/dump_frames

clean:
	rm -rf $(BIN) $(BIN)_host $(BIN)_fm1 $(OBJDIR) out
