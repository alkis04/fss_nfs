#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <sys/types.h>	     
#include <sys/socket.h>	     
#include <netinet/in.h>	     
#include <unistd.h>          
#include <netdb.h>	         
#include <stdlib.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include "read_write.h"
#include "sockets_module.h"
#include "sync_job.h"

#define BUF_SZ 4096
#define DEFAULT_WL 5

// Globals
int console_sock;
FILE *logfile;
pthread_mutex_t msg_mtx;

// Functions

typedef struct {
    syncJob *queue;
    int start;
    int end;
    int count;
    int bufferSize;
    pthread_mutex_t mtx;
    pthread_cond_t cond_nonempty;
    pthread_cond_t cond_nonfull;
    int shutdown_flag;
} Buffer;

// Syncing functions
// Add
void addFiles(char *source, char *target, char *source_ip, char *target_ip, int port_source, int port_target, Buffer *bufferJob);
int job_exists(Buffer *bufferJob, syncJob *job);
// Cancel
void cancelJobs(Buffer *bufferJob, char *folder_path);
// Worker functions (does the syncjob)
int worker(syncJob *job);
int send_PUSH(char *buf, int sock_trgt, char *path_trgt, ssize_t size);
int send_PULL_PUSH(char *buf, char *source_ip, char *target_ip, int port_source, int port_target, char *path_src, char *path_trgt);

// Buffer consumer/producer functions
void buffer_init(Buffer *bufferJob, int bufferSize);
void buffer_destroy(Buffer *bufferJob);
void buffer_place(Buffer *bufferJob, syncJob *job);
void *buffer_consumer(void *arg);

// Messages
void time_to_string(time_t t, char *str);
void send_message(FILE *log_fd, int console_fd, char *msg);

int main(int argc, char *argv[])
{
    if(argc != 11)
    {
        fprintf(stderr, "Usage: ./nfs_manager -l <manager_logfile> -c <config_file> -n <worker_limit> -p <port_number> -b <bufferSize>\n");
        return 1;
    }
    if(strcmp(argv[1], "-l") != 0 || strcmp(argv[3], "-c") != 0 || strcmp(argv[5], "-n") != 0 || strcmp(argv[7], "-p") != 0 || strcmp(argv[9], "-b") != 0)
    {
        fprintf(stderr, "Usage: ./nfs_manager -l <manager_logfile> -c <config_file> -n <worker_limit> -p <port_number> -b <bufferSize>\n");
        return 1;
    }
    char *manager_logfile = argv[2];
    char *config_file = argv[4]; 
    int worker_limit = atoi(argv[6]);
    int console_port = atoi(argv[8]); 
    int bufferSize = atoi(argv[10]);
    if(worker_limit <= 0) worker_limit = DEFAULT_WL;


    //initiliaze the buffer
    Buffer bufferJob;
    buffer_init(&bufferJob, bufferSize);
    pthread_mutex_init(&msg_mtx, 0);


    // create the worker threads
    pthread_t workers[worker_limit];
    for(int i = 0; i < worker_limit; ++i)
    {
        if(pthread_create(&workers[i], NULL, buffer_consumer, &bufferJob) != 0) 
        { perror("pthread_create"); exit(EXIT_FAILURE); }
    }

    
    FILE *config = fopen(config_file, "r");
    if(!config) { perror("fopen"); exit(EXIT_FAILURE); }

    logfile = fopen(manager_logfile, "w"); // overwrite if exists 
    if(!logfile) { perror("fopen"); exit(EXIT_FAILURE); }

    // example: /source1@127.0.0.1:5090 /source2@127.0.0.1:5091
    char buffer[BUF_SZ];
    char source[PATH_MAX], target[PATH_MAX];
    int source_port, target_port;

    while(fgets(buffer, sizeof(buffer), config))
    {
        if(sscanf(buffer, "%s %s", source, target) == 2)
        {
            // fprintf(stderr, "source:<%s>, target: <%s>\n", source, target);
            char *source_name = strtok(source, "@");
            char *source_ip = strtok(NULL, ":");
            char *source_port_str = strtok(NULL, " "); source_port = atoi(source_port_str);
            char *target_name = strtok(target, "@");
            char *target_ip = strtok(NULL, ":");
            char *target_port_str = strtok(NULL, " \n"); target_port = atoi(target_port_str);

            addFiles(source_name, target_name, source_ip, target_ip, source_port, target_port, &bufferJob);
        }
    }
    fclose(config);


    memset(buffer, 0, sizeof(buffer));
    console_sock = open_socket(console_port);
    if(console_sock < 0) { perror("open_socket"); exit(EXIT_FAILURE); }
    while(1)
    {
        ssize_t bytes_read = 0, l;
        while( (l = myread(console_sock, buffer + bytes_read, BUF_SZ - bytes_read - 1)) > 0 )
        {
            bytes_read += l;
            if(bytes_read >= BUF_SZ - 1 || buffer[bytes_read - 1] == '\0') break; 
        } 
        if(l < 0) { perror("read"); close(console_sock); exit(EXIT_FAILURE); }
        if(l == 0) break; // console closed
        char *cmnd = strtok(buffer, " \n");

        if(!strcmp(cmnd, "add"))
        {
            char *source_name = strtok(NULL, "@");
            char *source_ip = strtok(NULL, ":");
            char *source_port_str = strtok(NULL, " ");
            int source_port = atoi(source_port_str);
            char *target_name = strtok(NULL, "@");
            char *target_ip = strtok(NULL, ":");
            char *target_port_str = strtok(NULL, " \n");
            int target_port = atoi(target_port_str);

            addFiles(source_name, target_name, source_ip, target_ip, source_port, target_port, &bufferJob);
            write_all(console_sock, ".\n", 2);
        }
        if(!strcmp(cmnd, "cancel"))
        {
            char *folder_path = strtok(NULL, " \n");
            if(folder_path)
                cancelJobs(&bufferJob, folder_path);
            write_all(console_sock, ".\n", 2);
        }
        if(!strcmp(cmnd, "shutdown")) break;
	}

    send_message(NULL, console_sock, "Shutting down manager...");
    bufferJob.shutdown_flag = 1;

    pthread_cond_broadcast(&bufferJob.cond_nonempty); // wake up all consumers
    send_message(NULL, console_sock, "Waiting for all active workers to finish.");
    for(int i = 0; i < worker_limit; ++i)
    {
        pthread_join(workers[i], NULL);
    }
    send_message(NULL, console_sock, "Processing remaining queued tasks.");
    
    buffer_destroy(&bufferJob);
    fclose(logfile);

    send_message(NULL, console_sock, "Manager shutdown complete.");
    write_all(console_sock, ".\n", 2);
    pthread_mutex_destroy(&msg_mtx);
    close(console_sock);
    return 0;
}

/* * * *            FUNCTIONS    * * * * */
/* * * * * * * * * * * * * * * * * * * * */





/* * * *     Syncing Functions  * * * * */
// Add
int job_exists(Buffer *bufferJob, syncJob *job) // returns 1 if the job is in the buffer, else 0
{
    pthread_mutex_lock(&bufferJob->mtx);

    int found = 0;
    for(int i = 0; i < bufferJob->count; ++i)
    {
        int index = (i + bufferJob->start) % bufferJob->bufferSize;
        syncJob *job_buf = &bufferJob->queue[index];

        if(strcmp(job_buf->source_name, job->source_name) == 0 && strcmp(job_buf->source_ip, job->source_ip) == 0 &&
           strcmp(job_buf->target_name, job->target_name) == 0 && strcmp(job_buf->target_ip, job->target_ip) == 0 &&
           job_buf->source_port == job->source_port && job_buf->target_port == job->target_port )
        {
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&bufferJob->mtx);
    return found;
}
// adds the files to the buffer
void addFiles(char *source, char *target, char *source_ip, char *target_ip, int port_source, int port_target, Buffer *bufferJob)
{
    // for a source and a target folder
    // send LIST
    // then add the files to the buffer
    if(source[0] == '/') source++; // remove the leading /
    if(target[0] == '/') target++;

    int             port, sock;
    char            buf[BUF_SZ+1];
    struct sockaddr_in server;
    struct sockaddr *serverptr = (struct sockaddr*)&server;
    struct hostent *rem;
    /* Create socket */
    if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0)
        perror("socket");
    /* Find server address */
    if ((rem = gethostbyname(source_ip)) == NULL) {
        herror("gethostbyname"); exit(1);
    }
    port = port_source; /*Convert port number to integer*/
    server.sin_family = AF_INET;       /* Internet domain */
    memcpy(&server.sin_addr, rem->h_addr, rem->h_length);
    server.sin_port = htons(port);         /* Server port */
    /* Initiate connection */
    if (connect(sock, serverptr, sizeof(server)) < 0)
        perror("connect");

    snprintf(buf, sizeof(buf), "LIST %s\n", source);
    write_all(sock, buf, strlen(buf)); // send the command to the nfs_client

    ssize_t l, bytes_read = 0;
    memset(buf, 0, BUF_SZ);
    int break_flag = 0;
    while((l = read(sock, buf + bytes_read, BUF_SZ - bytes_read )) > 0 )
    {
        bytes_read += l;
        char *cur_name = buf, *newline_pos;
        while((newline_pos = memchr(cur_name, '\n', bytes_read - (cur_name-buf) )))
        {
            newline_pos[0] = '\0';
            if(cur_name[0] == '.')
            {
                break_flag = 1;
                break;
            }
            char source_name[PATH_MAX+2], target_name[PATH_MAX+2];
            snprintf(source_name, sizeof(source_name), "%s/%s", source, cur_name);
            snprintf(target_name, sizeof(target_name), "%s/%s", target, cur_name);
            syncJob *job;
            job = createJob(source_name, source_ip, port_source, target_name, target_ip, port_target);

            char msg[2*(PATH_MAX+ INET_ADDRSTRLEN + 30)];
            if(job_exists(bufferJob, job))
            {
                snprintf(msg, sizeof(msg), "Already in queue: /%s@%s:%d", source_name, source_ip, port_source);
                send_message(NULL, console_sock, msg);
            }
            else
            {
                snprintf(msg, sizeof(msg), "Added file: /%s@%s:%d -> /%s@%s:%d", source_name, source_ip, port_source, target_name, target_ip, port_target);
                send_message(logfile, console_sock, msg);
                buffer_place(bufferJob, job);
            }
            free(job);
            cur_name = newline_pos + 1;
        }
        if(break_flag) break;

        size_t left_in_buffer = bytes_read - (cur_name - buf);
        if(left_in_buffer) memmove(buf, cur_name, left_in_buffer);
        bytes_read = left_in_buffer;

    }
    if(l < 0) {perror("read"); close(sock); exit(EXIT_FAILURE); }
    if(!break_flag) {close(sock); return;} // nfs_client didnt sent .
    close(sock); /* Close socket */
    // fprintf(stderr, "file add done\n");
}
// Cancel

void cancelJobs(Buffer *bufferJob, char *folder_path)
{
    pthread_mutex_lock(&bufferJob->mtx);
    int copy_to_index = bufferJob->start;
    int remained = 0, new_start = -1;
    int deleted = 0; // folders@hosts:ip
    char **dir_host_canceled = calloc(bufferJob->count, sizeof(char *));
    if(!dir_host_canceled) { perror("calloc"); exit(EXIT_FAILURE); }
    for(int i = 0; i < bufferJob->count; ++i)
    {
        int index = (i + bufferJob->start) % bufferJob->bufferSize;
        syncJob *job = &bufferJob->queue[index];
        int len = strlen(folder_path);
        //                                                                                          if the / is in the folder path then we have already compare it
        //                                                                                          if not we need to check that the path we find ends with / (because it might be a part of a folder name)

        if(!((strncmp(job->source_name, folder_path, len)) == 0 && (job->source_name[len] == '/'  || folder_path[len-1] == '/'))) // not equal
        {
            ++remained;
            if(copy_to_index != index)
            {
                bufferJob->queue[copy_to_index] = *job;
            }
            if(new_start == -1) new_start = copy_to_index;
            ++copy_to_index;
            copy_to_index %= bufferJob->bufferSize;
        }
        else // skips this job
        {
            // check if the source_folder@host:port is in the dir_host_canceled and add it
            char *dir_host = malloc(PATH_MAX + INET_ADDRSTRLEN + 30); // enough space for source_name, source_ip and source_port
            if(!dir_host) { perror("malloc"); exit(EXIT_FAILURE); }
            snprintf(dir_host, PATH_MAX + INET_ADDRSTRLEN + 30, "%s@%s:%d", job->source_name, job->source_ip, job->source_port);
            dir_host_canceled[deleted] = dir_host; // store the canceled job
            ++deleted;
        }
    }
    bufferJob->count = remained;
    bufferJob->start = new_start;
    if(remained > 0)
        bufferJob->end = (remained + new_start - 1) % bufferJob->bufferSize;
    else // remained = 0
    {
        bufferJob->end = -1;
        bufferJob->start = 0;
    }

    pthread_cond_broadcast(&bufferJob->cond_nonfull); // wake up all producers since multiple positions are now available
    pthread_mutex_unlock(&bufferJob->mtx);
    char msg[BUF_SZ];
    if(deleted > 0)
    {
        for(int j = 0; j < deleted; ++j)
        {
            if(!dir_host_canceled[j]) continue;
            for(int k = j + 1; k < deleted; ++k)
            {
                if(!dir_host_canceled[k]) continue;
                if(strcmp(dir_host_canceled[j], dir_host_canceled[k]) == 0) // remove duplicates
                {
                    free(dir_host_canceled[k]);
                    dir_host_canceled[k] = NULL;
                }
            }
            snprintf(msg, sizeof(msg), "Synchronization stopped for /%s", dir_host_canceled[j]);
            send_message(logfile, console_sock, msg);
            free(dir_host_canceled[j]);
        }
    }
    else
    {
        snprintf(msg, sizeof(msg), "Directory not being synchronized: /%s", folder_path);
        send_message(NULL, console_sock, msg);
    }
    free(dir_host_canceled);
}

/* * * * Worker functions that do the sync job * * *  */

int worker(syncJob *job)
{
    
    // fprintf(stderr, "syncing <%s> from <%s:%d> to <%s:%d>\n", job->source_name, job->source_ip, job->source_port, job->target_ip, job->target_port);
    // connect to the source server & target server

    char buf[BUF_SZ];
    memset(buf, 0, sizeof(buf));
    // sleep(3); // for testing cancel
    if(send_PULL_PUSH(buf, job->source_ip, job->target_ip, job->source_port, job->target_port, job->source_name, job->target_name) < 0)
    {
        fprintf(stderr, "Error sending PULL and PUSH commands\n");
        return 1;
    }

    // fprintf(stderr, "syncing done for <%s> from <%s:%d> to <%s:%d>\n", job->source_name, job->source_ip, job->source_port, job->target_ip, job->target_port);

    return 1;
}

int send_PULL_PUSH(char *buf, char *source_ip, char *target_ip, int port_source, int port_target, char *path_src, char *path_trgt)
{

    int sock_src = connect_to(source_ip, port_source);
    if(sock_src < 0) { perror("connect_to source"); return -1; }
    int sock_trgt;
    char cmnd_buf[PATH_MAX];
    snprintf(cmnd_buf, sizeof(cmnd_buf), "PULL %s\n", path_src);
    if(write_all(sock_src, cmnd_buf, strlen(cmnd_buf)) < 0) 
    { perror("write"); return -1; }

    ssize_t l = 0, fsize;

    while( (read(sock_src, &buf[l], 1) > 0) && l < BUF_SZ - 1 && buf[l] != ' ')
    {
        l++;
    }
    if(l <= 0 || l >= BUF_SZ - 1) { perror("read"); exit(EXIT_FAILURE); }
    buf[l] = '\0';
    fsize = strtol(buf, NULL, 10);
    // printf("File size: %ld\n", fsize);
    if(fsize < 0)
    {
        ssize_t bytes_read = 0, l;
        while((l = read(sock_src, buf+bytes_read, BUF_SZ-bytes_read)) > 0 && bytes_read < BUF_SZ)
        {
            bytes_read += l;
        }

        char *ptr;
        char *err_msg = strtok_r(buf, "[]", &ptr);
        char msg[2*(PATH_MAX + INET_ADDRSTRLEN + 200)];
        char *path_src_dup = strdup(path_src);
        char *fname = strrchr(path_src_dup, '/') + 1; // skip the /
        snprintf(msg, sizeof(msg), "[/%s@%s:%d] [/%s@%s:%d] [%ld] [PULL] [ERROR] [File: %s - %s]", path_src, source_ip, port_source, path_trgt, target_ip, port_target, pthread_self(), fname, err_msg);
        send_message(logfile, -1, msg);
        free(path_src_dup);
    }
    else
    {
        // Send PUSH -1
        sock_trgt = connect_to(target_ip, port_target);
        if(sock_trgt < 0) { perror("connect_to target"); close(sock_src); return -1; }
        send_PUSH(buf, sock_trgt, path_trgt, -1);
        ssize_t bytes_read = 0;
        while(bytes_read < fsize)
        {
            ssize_t n = read(sock_src, buf, fsize - bytes_read > BUF_SZ ? BUF_SZ:fsize-bytes_read);
            if(n < 0) { perror("read"); exit(EXIT_FAILURE); }
            if(n == 0) break; // EOF
            bytes_read += n; 

            sock_trgt = connect_to(target_ip, port_target);
            if(sock_trgt < 0) { perror("connect_to target"); close(sock_src); return -1; }
            int r = send_PUSH(buf, sock_trgt, path_trgt, n);
            if(r == 0)
            {
                char msg[2*(PATH_MAX + INET_ADDRSTRLEN + 200)];
                snprintf(msg, sizeof(msg), "[/%s@%s:%d] [/%s@%s:%d] [%ld] [PUSH] [SUCCESS] [%zd bytes pushed]", path_src, source_ip, port_source, path_trgt, target_ip, port_target, pthread_self(), n);
                send_message(logfile, -1, msg);
            }
            else
            {
                char msg[2*(PATH_MAX + INET_ADDRSTRLEN + 200)];
                snprintf(msg, sizeof(msg), "[/%s@%s:%d] [/%s@%s:%d] [%ld] [PUSH] [ERROR] [? bytes pushed]", path_src, source_ip, port_source, path_trgt, target_ip, port_target, pthread_self());
                send_message(logfile, -1, msg);
            }
        }
        char msg[2*(PATH_MAX + INET_ADDRSTRLEN + 200)];
        snprintf(msg, sizeof(msg), "[/%s@%s:%d] [/%s@%s:%d] [%ld] [PULL] [SUCCESS] [%zd bytes pulled]", path_src, source_ip, port_source, path_trgt, target_ip, port_target, pthread_self(), bytes_read);
        send_message(logfile, -1, msg);
        // Send PUSH 0
        sock_trgt = connect_to(target_ip, port_target);
        if(sock_trgt < 0) { perror("connect_to target"); close(sock_src); return -1; }
        int r = send_PUSH(buf, sock_trgt, path_trgt, 0); // to indicate the end of the file transfer
        if(r == 0)
        {
            char msg[2*(PATH_MAX + INET_ADDRSTRLEN + 200)];
            snprintf(msg, sizeof(msg), "[/%s@%s:%d] [/%s@%s:%d] [%ld] [PUSH] [SUCCESS] [0 bytes pushed]", path_src, source_ip, port_source, path_trgt, target_ip, port_target, pthread_self());
            send_message(logfile, -1, msg);
        }
        else
        {
            char msg[2*(PATH_MAX + INET_ADDRSTRLEN + 200)];
            snprintf(msg, sizeof(msg), "[/%s@%s:%d] [/%s@%s:%d] [%ld] [PUSH] [ERROR] [? bytes pushed]", path_src, source_ip, port_source, path_trgt, target_ip, port_target, pthread_self());
            send_message(logfile, -1, msg);
        }
    }
    return 0;
}

int send_PUSH(char *buf, int sock_trgt, char *path_trgt, ssize_t size)
{
    char cmnd_buf[PATH_MAX];
    snprintf(cmnd_buf, sizeof(cmnd_buf), "PUSH %s %zd ", path_trgt, size);
    if(write_all(sock_trgt, cmnd_buf, strlen(cmnd_buf)) < 0) 
    { perror("write"); return -1; }

    if(size > 0)
    {
        if(write_all(sock_trgt, buf, size) < 0) 
        {
            perror("write");
            return -1; 
        }
    }

    if(read_all(sock_trgt, cmnd_buf, 1) <= 0)  // command never sent NULL back
    { perror("read"); return -1; }
    if(cmnd_buf[0] != '\0')
        return -1;

    return 0;
}

/* * *          Buffer consumer/producer   * * *  */

void buffer_init(Buffer *bufferJob, int bufferSize)
{
    bufferJob->start = 0;
    bufferJob->end = -1;
    bufferJob->count = 0;
    bufferJob->shutdown_flag = 0;
    bufferJob->bufferSize = bufferSize;
    pthread_mutex_init(&bufferJob->mtx, 0);
    pthread_cond_init(&bufferJob->cond_nonempty, 0);
    pthread_cond_init(&bufferJob->cond_nonfull, 0);
    bufferJob->queue = calloc(bufferSize, sizeof(syncJob));
    if(!bufferJob->queue) { perror("calloc"); exit(EXIT_FAILURE); }
}

void buffer_destroy(Buffer *bufferJob)
{
    pthread_mutex_destroy(&bufferJob->mtx);
    pthread_cond_destroy(&bufferJob->cond_nonempty);
    pthread_cond_destroy(&bufferJob->cond_nonfull);
    free(bufferJob->queue);
}

void buffer_place(Buffer *bufferJob, syncJob *job) 
{
	pthread_mutex_lock(&bufferJob->mtx);
	while (bufferJob->count >= bufferJob->bufferSize)
    {
		pthread_cond_wait(&bufferJob->cond_nonfull, &bufferJob->mtx);
	}
	bufferJob->end = (bufferJob->end + 1) % bufferJob->bufferSize;
    bufferJob->queue[bufferJob->end] = *job; // copy job data to buffer 
	bufferJob->count++;

	pthread_cond_signal(&bufferJob->cond_nonempty);
	pthread_mutex_unlock(&bufferJob->mtx);
}

void *buffer_consumer(void *arg)
{
    Buffer *bufferJob = (Buffer *)arg;
    syncJob job;
	while (1) {
		pthread_mutex_lock(&bufferJob->mtx);
		while(bufferJob->count <= 0 && !bufferJob->shutdown_flag)
		{
			pthread_cond_wait(&bufferJob->cond_nonempty, &bufferJob->mtx);
		}
		if(bufferJob->shutdown_flag && bufferJob->count <= 0)
        {
			pthread_mutex_unlock(&bufferJob->mtx);
			pthread_exit(0);
		}

        job = bufferJob->queue[bufferJob->start];
		bufferJob->start = (bufferJob->start + 1) % bufferJob->bufferSize;
		bufferJob->count--;
		pthread_cond_signal(&bufferJob->cond_nonfull);
		pthread_mutex_unlock(&bufferJob->mtx);
        worker(&job); // process the job
	}
	pthread_exit(0);
}


/* * *      Messages        * * */
void send_message(FILE *logf, int console_fd, char *msg)
{
    char tm_bf[30]; time_to_string(time(NULL), tm_bf);
    char msg_buf[BUF_SZ];
    snprintf(msg_buf, sizeof(msg_buf), "[%s] %s\n", tm_bf, msg);

    pthread_mutex_lock(&msg_mtx);
    if(logf)
        write_all(fileno(logf), msg_buf, strlen(msg_buf));

    if(console_fd > 0)
        write_all(console_fd, msg_buf, strlen(msg_buf));

    fprintf(stderr, "%s", msg_buf);
    pthread_mutex_unlock(&msg_mtx);
}

void time_to_string(time_t t, char *str)
{
    struct tm tm_info_s;
    struct tm *tm_info = localtime_r(&t, &tm_info_s);
    strftime(str, 30, "%Y-%m-%d %H:%M:%S", tm_info);
}