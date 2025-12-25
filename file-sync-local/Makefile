CC=gcc
CFLAGS=-Wall -Wextra -g3

all: fss_manager worker fss_console

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

fss_manager: sync_info.o pfds.o fss_manager.o queue_workers.o read_write.o
	$(CC) $(CFLAGS) read_write.o sync_info.o pfds.o fss_manager.o queue_workers.o -o fss_manager

worker: worker.o read_write.o
	$(CC) $(CFLAGS) read_write.o worker.o -o worker

fss_console: fss_console.o read_write.o
	$(CC) $(CFLAGS) read_write.o fss_console.o -o fss_console

clean:
	rm -f *.o worker fss_manager fss_console
