CC = gcc
CFLAGS = -Wall -g

witsshell: witsshell.c
	$(CC) -fsanitize=address $(CFLAGS) witsshell.c -o witsshell

clean:
	rm -f witsshell