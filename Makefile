CC=gcc
FLAGS=-std=c11 -Wall -g

all: mini-shell

mini-shell: mini-shell.c
	$(CC) $(FLAGS) mini-shell.c -o mini-shell

clean:
	rm -f mini-shell *.o
