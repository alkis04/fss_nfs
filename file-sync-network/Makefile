CC=gcc
CFLAGS=-Wall -Wextra -g3

all: nfs_manager nfs_client nfs_console

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

nfs_manager: nfs_manager.o read_write.o sockets_module.o sync_job.o 
	$(CC) $(CFLAGS) nfs_manager.o read_write.o sockets_module.o sync_job.o -o nfs_manager -lpthread

nfs_client: nfs_client.o read_write.o
	$(CC) $(CFLAGS) nfs_client.o read_write.o -o nfs_client

nfs_console: nfs_console.o read_write.o sockets_module.o
	$(CC) $(CFLAGS) nfs_console.o read_write.o sockets_module.o -o nfs_console

clean:
	rm -f *.o nfs_client nfs_manager nfs_console 
