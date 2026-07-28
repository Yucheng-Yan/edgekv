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

.PHONY: clean