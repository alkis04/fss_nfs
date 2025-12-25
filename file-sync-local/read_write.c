#include <stdio.h>
#include <unistd.h>
#include <errno.h>

ssize_t myread(int fd, void *address, ssize_t size)
{
    ssize_t bytes_read = 0, n = -1;
    char *address_c = (char *) address;
    while(n < 0){ // I use this to read at least a positive number of bytes (or EOF)
        // this is because in my code I don't know how many bytes I will read
        n = read(fd, address_c, size - bytes_read);
        if(n == -1){
            if(errno == EINTR) continue; // restart read 
            perror("read");
            return -1;
        }
        bytes_read += n;
        address_c += n;
    }
    return bytes_read;
}

ssize_t mywrite(int fd, void *address, ssize_t size)
{
    ssize_t bytes_written = 0, n = 0;
    char *address_c = (char *) address;
    while(bytes_written < size){
        n = write(fd, address_c, size - bytes_written);
        if(bytes_written == -1){
            if(errno == EINTR) continue; // restart write
            perror("write");
            return -1;
        }
        else if(n == 0) break; // EOF 
        address_c += n;
        bytes_written += n;
    }
    return bytes_written;
}