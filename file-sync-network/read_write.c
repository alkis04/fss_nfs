#include <stdio.h>
#include <unistd.h>
#include <errno.h>

// a better version of read that deals with some potential errors
ssize_t myread(int fd, void *address, ssize_t size)
{
    ssize_t n = -1;
    while(n < 0){ // I use this to read at least a positive number of bytes (or EOF)
        // this is because in my code I don't know how many bytes I will read
        n = read(fd, address, size);
        if(n == -1){
            if(errno == EINTR) continue; // restart read 
            perror("read");
            return -1;
        }
    }
    return n;
}

ssize_t mywrite(int fd, void *address, ssize_t size)
{
    ssize_t bytes_written = 0, n = 0;
    char *address_c = (char *) address;
    while(bytes_written < size){
        n = write(fd, address_c, size - bytes_written);
        if(n == -1){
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

// reads size number of bytes or fails
ssize_t read_all(int fd, void *address, ssize_t size)
{
    if(!size) return 0;
    ssize_t bytes_read = 0, n = 0;
    char *address_c = (char *) address;
    while(bytes_read < size){
        n = read(fd, address_c, size - bytes_read);
        if(n == -1){
            if(errno == EINTR) continue; // restart read 
            perror("read");
            return -1;
        }
        else if(n == 0)
            return -1; // because it wasn't able to read all the bytes
        address_c += n;
        bytes_read += n;
    }
    return bytes_read;
}

// writes size number of bytes or fails
ssize_t write_all(int fd, void *address, ssize_t size)
{
    if(!size) return 0;
    ssize_t bytes_written = 0, n = 0;
    char *address_c = (char *) address;
    while(bytes_written < size){
        n = write(fd, address_c, size - bytes_written);
        if(n == -1){
            if(errno == EINTR) continue; // restart write
            perror("write");
            return -1;
        }
        else if(n == 0)
            return -1; // because it wasn't able to write all the bytes
        address_c += n;
        bytes_written += n;
    }
    return bytes_written;
}