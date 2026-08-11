CC = gcc
CFLAGS = -g -std=c99 -Wall -Werror

mysh: mysh.o
	$(CC) $(CFLAGS) $^ -o $@

mysh.o: mysh.c
	$(CC) $(CFLAGS) -c $<


all: mysh


.PHONY: clean

clean:
	rm -f mysh *.o out.txt