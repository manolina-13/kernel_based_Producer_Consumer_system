CC = gcc
CFLAGS = -Wall -O2 -I../common

all: pc_tui pc_stress

pc_tui: pc_tui.c ../common/pc_common.h
	$(CC) $(CFLAGS) -o pc_tui pc_tui.c -lncurses -lpthread

pc_stress: pc_stress.c ../common/pc_common.h
	$(CC) $(CFLAGS) -o pc_stress pc_stress.c -lpthread

clean:
	rm -f pc_tui pc_stress
