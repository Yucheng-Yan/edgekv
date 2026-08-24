CC       = gcc
CFLAGS   = -std=c11 -Wall -Wextra -g -O0 -D_GNU_SOURCE -Isrc
TARGET   = edgekv

SRCS     = $(wildcard src/*.c src/*/*.c)
OBJS     = $(SRCS:.c=.o)
LIB_SRCS = $(filter-out src/main.c, $(SRCS))

TEST_SRCS  = $(wildcard test/*.c)
TESTFLAGS  = -std=c11 -Wall -Wextra -g -D_GNU_SOURCE -Isrc \
             -fsanitize=address,undefined

BENCH      = bench/bench
BENCHFLAGS = -std=c11 -O2 -D_GNU_SOURCE -Isrc

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

test: $(LIB_SRCS) $(TEST_SRCS)
	@for t in $(TEST_SRCS); do \
	    out=/tmp/edgekv_$$(basename $$t .c); \
	    $(CC) $(TESTFLAGS) -o $$out $(LIB_SRCS) $$t || exit 1; \
	    echo "--- $$t"; \
	    $$out || exit 1; \
	done

crash: $(TARGET)
	python3 test/crash_test.py

$(BENCH): bench/bench.c $(LIB_SRCS)
	$(CC) $(BENCHFLAGS) -o $@ $^

bench: $(BENCH)
	./$(BENCH)

check: test crash

clean:
	rm -f $(OBJS) $(TARGET) $(BENCH)

.PHONY: clean test crash bench check
