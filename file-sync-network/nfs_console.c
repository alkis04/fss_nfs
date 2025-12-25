#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <arpa/inet.h>
#include <poll.h>
#include <time.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <netdb.h>
#include <sys/socket.h>

#include "read_write.h"
#include "sockets_module.h"

#define BUF 4096

void time_to_string(char *str)
{
    time_t t = time(NULL);
    struct tm *tm_info = localtime(&t);
    strftime(str, 30, "%Y-%m-%d %H:%M:%S", tm_info);
}

int main(int argc, char *argv[])
{
    if(argc < 7) // -l <console-logfile>
    {
        fprintf(stderr, "Arguments\n");
        return 1;
    }

    if(strcmp(argv[1], "-l") != 0 || strcmp(argv[3], "-h") != 0 || strcmp(argv[5], "-p") != 0)
    {
        fprintf(stderr, "Arguments\n");
        return 1;
    }

    FILE *logfile = fopen(argv[2], "w");
    char *host_ip = argv[4];
    int port = atoi(argv[6]);

    int socket = connect_to(host_ip, port);

    if(socket < 0)
    {
        exit(EXIT_FAILURE);
    }

    char cmnd_buf[BUF];
    char output_buf[BUF];

    int shutdown = 0;
    while(!shutdown && fgets(cmnd_buf, sizeof(cmnd_buf), stdin))
    {
        char *cmnd_copy = strdup(cmnd_buf);
        char *cmnd = strtok(cmnd_buf, " \n");
        if(!cmnd) { free(cmnd_copy); continue; } // empty line

        if(!strcmp(cmnd, "add"))
        {
            char *src = strtok(NULL, " \n");
            char *trgt = strtok(NULL, " \n");
            if (!src || !trgt)
            {
                fprintf(stderr, "error parsing command\n");
                free(cmnd_copy);
                continue;
            }
            char time_str[30]; time_to_string(time_str);
            fprintf(logfile, "[%s] Command add %s -> %s\n", time_str, src, trgt);
        }
        else if(!strcmp(cmnd, "cancel"))
        {
            char *src = strtok(NULL, " \n");
            if(!src)
            {
                fprintf(stderr, "error parsing command\n");
                free(cmnd_copy);
                continue;
            }
            char time_str[30]; time_to_string(time_str);
            fprintf(logfile, "[%s] Command cancel %s\n", time_str, src);
        }
        else if(!strcmp(cmnd, "shutdown"))
        {
            char time_str[30]; time_to_string(time_str);
            fprintf(logfile, "[%s] Command shutdown\n", time_str);
            shutdown = 1;
        }
        else { free(cmnd_copy); continue; } // ignore

        mywrite(socket, cmnd_copy, strlen(cmnd_copy) + 1); // write to socket, sent the \0 to as well
        free(cmnd_copy);
        memset(output_buf, 0, sizeof(output_buf));
        
        ssize_t bytes_read = 0, l;
        int break_flag = 0;
        while((l = read(socket, output_buf + bytes_read, BUF - bytes_read )) > 0 )
        {
            bytes_read += l;
            char *cur_msg = output_buf, *newline_pos;
            while((newline_pos = memchr(cur_msg, '\n', bytes_read - (cur_msg-output_buf) )))
            {
                newline_pos[0] = '\0';
                if(cur_msg[0] == '.')
                {
                    break_flag = 1;
                    break;
                }

                fprintf(stderr, "%s\n", cur_msg);
                fprintf(logfile, "%s\n", cur_msg);
                fflush(logfile);

                cur_msg = newline_pos + 1;
            }
            if(break_flag) break;

            size_t left_in_buffer = bytes_read - (cur_msg - output_buf);
            if(left_in_buffer) memmove(output_buf, cur_msg, left_in_buffer);
            bytes_read = left_in_buffer;

        }
    }

    close(socket);
    fclose(logfile);
    return 0;
}