// nfs client works as a SERVER

#include <stdio.h>
#include <string.h>
#include <sys/wait.h>	     
#include <sys/types.h>	     
#include <sys/socket.h>	     
#include <netinet/in.h>	     
#include <netdb.h>	         
#include <unistd.h>	         
#include <stdlib.h>	         
#include <ctype.h>	         
#include <limits.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>

#define CMND_BUF_SZ 4096
#define BUF_SZ 4096

void child_server(int newsock);
void perror_exit(char *message);
void sigchld_handler (int sig);
void send_error_pull(int err, int sock);

ssize_t myread(int fd, void *address, ssize_t size);
ssize_t read_all(int fd, void *address, ssize_t size);
ssize_t write_all(int fd, void *buff, ssize_t size);

int main(int argc, char *argv[])
{
    if(argc < 3 || strcmp(argv[1], "-p") != 0)
    {
        fprintf(stderr, "Arguments\n");
        return 1;
    }

    int port = atoi(argv[2]);
    int sock, newsock;
    struct sockaddr_in server;
    struct sockaddr *serverptr=(struct sockaddr *)&server;
    signal(SIGCHLD, sigchld_handler);

    /* Create socket */
    if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0)
        perror_exit("socket");
    server.sin_family = AF_INET;       /* Internet domain */
    server.sin_addr.s_addr = htonl(INADDR_ANY);
    server.sin_port = htons(port);      /* The given port */
    if (bind(sock, serverptr, sizeof(server)) < 0) /* Bind socket to address */ 
        perror_exit("bind");
    if (listen(sock, 5) < 0) perror_exit("listen"); /* Listen for connections */ 
    while (1) 
    {
        /* accept */
    	if ((newsock = accept(sock, NULL, NULL)) < 0) perror_exit("accept");
    	switch (fork()) {    /* Create child for serving client */
    	case -1:     /* Error */
    	    perror("fork"); break;
    	case 0:	     /* Child process */
    	    close(sock); child_server(newsock);
    	    exit(0);
    	}
    	close(newsock); /* parent closes socket to client            */
			/* must be closed before it gets re-assigned */
    }
}

void child_server(int newsock) {
    char cmnd_buf[CMND_BUF_SZ]; 
    memset(cmnd_buf, 0, sizeof(cmnd_buf)); // clear the buffer
    ssize_t l, bytes_read = 0;
    char *buf_ptr = cmnd_buf;

    l = read_all(newsock, cmnd_buf, 4); // LIST, PUSH, PULL are all 4 bytes
    if(l < 0) { perror("read"); close(newsock); return; }
    if(l == 0) { close(newsock); return; } // EOF

    if(strncmp(cmnd_buf, "LIST", 4) == 0)
    {
        bytes_read = 4;
        while ((l = myread(newsock, cmnd_buf + bytes_read, CMND_BUF_SZ - bytes_read)) > 0 && bytes_read < CMND_BUF_SZ)
        {
            bytes_read += l;
            if(bytes_read >= CMND_BUF_SZ - 1) break; // buffer is full
            if(buf_ptr[bytes_read - 1] == '\n') break; // end of command
        }
        if (l <= 0) { perror("read"); close(newsock); return; }
        if(cmnd_buf[bytes_read - 1] != '\n') { close(newsock); return; }
        char *path = strtok(cmnd_buf + 4, " \n");

        DIR *d = opendir(path);
        if(!d) {write_all(newsock, ".\n", 2); close(newsock); return;} // if the directory doesn't exist treat it as empty
        struct dirent *dir;
        while((dir = readdir(d)))
        {
            if(!strcmp(dir->d_name, ".") || !strcmp(dir->d_name, ".."))
                continue;
            struct stat sstat;
            char fpath[PATH_MAX];
            snprintf(fpath, sizeof(fpath), "%s/%s", path, dir->d_name);
            if(stat(fpath, &sstat))
            { perror("stat"); continue; } // if something goes wrong with one file, skip it
            if(!S_ISREG(sstat.st_mode)) continue; // skip non regular files
            char name_buf[PATH_MAX];
            snprintf(name_buf, sizeof(name_buf), "%s\n", dir->d_name);
            if(write_all(newsock, name_buf, strlen(name_buf)) <0)
            { close(newsock); return; }
        }
        closedir(d);
        write_all(newsock, ".\n", 2);
    }
    else if(strncmp(cmnd_buf, "PULL", 4) == 0)
    {
        bytes_read = 4;
        while ((l = myread(newsock, cmnd_buf + bytes_read, CMND_BUF_SZ - bytes_read)) > 0 && bytes_read < CMND_BUF_SZ)
        {
            bytes_read += l;
            if(bytes_read >= CMND_BUF_SZ - 1) break; // buffer is full
            if(buf_ptr[bytes_read - 1] == '\n') break; // end of command
        }
        if (l <= 0) { perror("read"); close(newsock); return; }
        if(cmnd_buf[bytes_read - 1] != '\n') { close(newsock); return; }
        char *path = strtok(cmnd_buf + 4, " \n");
        int err;
        char buf[BUF_SZ];
        int fd;
        if( (fd = open(path, O_RDONLY)) == -1) { send_error_pull(errno, newsock); close(newsock); return; }
        // Get the file size with stat
        struct stat sstat;
        if((err = stat(path, &sstat)) < 0) { send_error_pull(errno, newsock);  close(newsock); return; }
        if(!S_ISREG(sstat.st_mode)) { close(newsock); return; } // ignore, we shouldn't send a non regular file on a push command

        // Sent filesize
        ssize_t fsize = sstat.st_size;
        snprintf(buf, sizeof(buf), "%ld ", fsize);
        if(write_all(newsock, buf, strlen(buf)) < 0) { perror("write"); close(newsock); return; }

        // Sent the file
        ssize_t read_bytes, written_bytes;
        while( (read_bytes = myread(fd, buf, BUF_SZ)) > 0)
        {
            written_bytes = write_all(newsock, buf, read_bytes);
            if(written_bytes < 0) { perror("write"); close(newsock); close(fd); return;
            }
        }
        if(read_bytes < 0) { perror("read"); send_error_pull(errno, newsock); close(newsock); close(fd); return; }
        close(fd);
    }
    else if(strncmp(cmnd_buf, "PUSH", 4) == 0)
    {
        // read one by one until two spaces
        bytes_read = 4;
        int spaces = 0;
        while((l = read_all(newsock, cmnd_buf + bytes_read, 1)) > 0 && bytes_read < CMND_BUF_SZ - 1)
        {
            bytes_read += l;
            if(cmnd_buf[bytes_read-1] == ' ') ++spaces; 
            if(spaces == 3) break; // PUSH <space> path <space> chunk <space>
        }
        char *path = strtok(cmnd_buf + 4, " \n");
        char *chunk_size = strtok(NULL, " \n");
        ssize_t size = strtol(chunk_size, NULL, 10);

        // fprintf(stderr, "PUSH path: <%s> chunk_size str: <%s> long: <%ld> \n", path, chunk_size, size);
        int fd;

        if(size < 0) 
        {
            // open the file for writing and truncate it if it exists
            fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if(fd < 0) 
            {
                close(newsock);
                return;
            }
            close(fd);
        }
        else if(size > 0)
        {
            char *data = chunk_size + strlen(chunk_size) + 1; // skip the space
            ssize_t data_in_cmnd_buf = bytes_read - (data - cmnd_buf);
            fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);

            if (data_in_cmnd_buf >= size)
            {
                write_all(fd, data, size); // append only the first 'size' bytes
                close(fd);
            }
            else // data_in_cmnd_buf < size : continue reading from socket
            {
                write_all(fd, data, data_in_cmnd_buf); // write the data already in the command buffer
                char buf[BUF_SZ];
                // ssize_t bytes_to_read = size - data_in_cmnd_buf;
                ssize_t bytes_read = data_in_cmnd_buf, l;
                while(bytes_read < size)
                {
                    l = read_all(newsock, buf, size - bytes_read > BUF_SZ ? BUF_SZ : size - bytes_read);
                    if(l < 0) { perror("read"); close(newsock); return; }
                    if(l == 0) break; // EOF

                    write_all(fd, buf, l);
                    bytes_read += l;
                }
                close(fd);
            }
        }
        write_all(newsock, "", 1);
    }
    close(newsock);	  /* Close socket */
}

// Sends -1 [error message]
void send_error_pull(int err, int sock)
{
    char *err_msg = strerror(err);
    char buf[BUF_SZ];

    snprintf(buf, sizeof(buf), "-1 [%s]", err_msg);
    write_all(sock, buf, strlen(buf));

    fprintf(stderr, "There was an error: <%s>\n", buf);
}

/* Wait for all dead child processes */
void sigchld_handler (int sig) {
    (void)sig;
	while (waitpid(-1, NULL, WNOHANG) > 0);
}

void perror_exit(char *message) {
    perror(message);
    exit(EXIT_FAILURE);
}


