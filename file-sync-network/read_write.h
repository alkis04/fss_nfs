// read and write wrapper functions that handle some possible errors
#ifndef H_READ_WRITE__
#define H_READ_WRITE__

#include <sys/types.h>
ssize_t myread(int fd, void *address, ssize_t size);
ssize_t mywrite(int fd, void *address, ssize_t size);
ssize_t read_all(int fd, void *address, ssize_t size);
ssize_t write_all(int fd, void *address, ssize_t size);


#endif // H_READ_WRITE__

