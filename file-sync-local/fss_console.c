#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <time.h>

#include "read_write.h"

#define FSS_IN_PIPE "/tmp/fss_in_pipe"
#define FSS_OUT_PIPE "/tmp/fss_out_pipe"

#define BUF 4096

void time_to_string(char *str)
{
    time_t t = time(NULL);
    struct tm *tm_info = localtime(&t);
    strftime(str, 30, "%Y-%m-%d %H:%M:%S", tm_info);
}
int main(int argc, char *argv[])
{
    if(argc < 3) // -l <console-logfile>
    {
        fprintf(stderr, "Arguments\n");
        return 1;
    }

    if(strcmp(argv[1], "-l") != 0)
    {
        fprintf(stderr, "Arguments\n");
        return 1;
    }

    FILE *logfile = fopen(argv[2], "w");

    // open fss_out for read
    int fss_out = open(FSS_OUT_PIPE, O_RDWR);
    if(fss_out == -1)
    {
        perror("open");
        exit(EXIT_FAILURE);
    }
    int fss_in = open(FSS_IN_PIPE, O_WRONLY); // and write to fss_in (to manager)
    if(fss_in == -1)
    {
        if(errno == ENXIO)
        {
            fprintf(stderr, "fss_manager has not started\n");
            exit(EXIT_FAILURE);
        }
        perror("open");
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
        else if(!strcmp(cmnd, "status"))
        {
            char *src = strtok(NULL, " \n");
            if(!src)
            {
                fprintf(stderr, "error parsing command\n");
                free(cmnd_copy);
                continue;
            }
            char time_str[30]; time_to_string(time_str);
            fprintf(logfile, "[%s] Command status %s\n", time_str, src);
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
        else if(!strcmp(cmnd, "sync"))
        {
            char *src = strtok(NULL, " \n");
            if(!src)
            {
                fprintf(stderr, "error parsing command\n");
                free(cmnd_copy);
                continue;
            }
            char time_str[30]; time_to_string(time_str);
            fprintf(logfile, "[%s] Command sync %s\n", time_str, src);
        }
        else if(!strcmp(cmnd, "shutdown"))
        {
            char time_str[30]; time_to_string(time_str);
            fprintf(logfile, "[%s] Command shutdown\n", time_str);
            shutdown = 1;
        }
        else { free(cmnd_copy); continue; } // ignore
        
        mywrite(fss_in, cmnd_copy, strlen(cmnd_copy) + 1); // write to fss_in, sent the \0 to as well
        free(cmnd_copy);
        memset(output_buf, 0, sizeof(output_buf));
        
        char *p, *ptr = output_buf;
        ssize_t l, total_read=0;
        do 
        {
            l = myread(fss_out, output_buf + total_read, sizeof(output_buf) - total_read -1); // the output buffer has enough space for the command outputs 
            output_buf[total_read + l] = '\0'; 
            // check if there is a whole line in the buffer
            while( (p = strchr(ptr, '\n')) != NULL) // find the next line
            {
                *p = '\0';
                printf("%s\n", ptr); // prints the line
                fprintf(logfile, "%s\n", ptr);
                ptr = p + 1; // move the pointer to the next line
                *p = '\n';
            }
            total_read += l;

        } while(l > 0 &&  output_buf[total_read-1] != '\0' && total_read < (ssize_t)(sizeof(output_buf)-1));
        if (total_read <= 0) exit(EXIT_FAILURE);
    }
    
    close(fss_out);
    close(fss_in);
    
    fclose(logfile);
    return 0;
}