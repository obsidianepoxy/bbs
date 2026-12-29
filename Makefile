CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra

bbs: bbs.c
	$(CC) $(CFLAGS) -o bbs bbs.c

clean:
	rm -f bbs board.txt who.txt who.tmp

.PHONY: clean
