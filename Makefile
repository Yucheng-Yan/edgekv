CC      = gcc
CFLAGS = -std=c11 -Wall -Wextra -g -O0 -D_GNU_SOURCE -Isrc
TARGET  = edgekv
SRCS = $(wildcard src/*.c src/*/*.c)
OBJS    = $(SRCS:.c=.o)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)

TEST_SRCS  = $(wildcard test/*.c)
LIB_SRCS   = $(filter-out src/main.c, $(SRCS))
TESTFLAGS  = -std=c11 -Wall -Wextra -g -D_GNU_SOURCE -Isrc \
             -fsanitize=address,undefined

test: $(LIB_SRCS) $(TEST_SRCS)
	$(CC) $(TESTFLAGS) -o /tmp/edgekv_test $(LIB_SRCS) $(TEST_SRCS)
	/tmp/edgekv_test

.PHONY: clean test