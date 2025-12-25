#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <sys/poll.h>
#include <limits.h>
#include <sys/inotify.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>

#include "sync_info.h"
#include "pfds.h"
#include "queue_workers.h"

#include "read_write.h"

#define BUF 4096 
#define DEFAULT_WORKER_LIMIT 5

#define FSS_IN_PIPE "/tmp/fss_in_pipe"
#define FSS_OUT_PIPE "/tmp/fss_out_pipe"

typedef struct {
    WQ *wq;
    int max_workers;
    int active_workers;
    int *worker_PIDs;
    int *sync_command; // this will hold 1 if the worker started from a sync command, 0 otherwise
    operation *ops; // operation per worker
    SI_node **si_node; // each worker works either on a full catalog or on a file that 
                        // exist on a catalog. In both cases the catalog should be registered on sync_info structure.
} worker_stats;

void time_to_string(time_t t, char *str)
{
    struct tm *tm_info = localtime(&t);
    strftime(str, 30, "%Y-%m-%d %H:%M:%S", tm_info);
}

int exec_worker(const char *worker_path, const char *src, const char *trgt, const char *fname, const char *op, pid_t *pid)
{
    
    int fd[2];
    if(pipe(fd) == -1) { perror("pipe"); return -1; }

    if((*pid = fork()) < 0) { perror("fork"); close(fd[0]); close(fd[1]); return -1; }
    else if(*pid == 0) // child
    {
        close(fd[0]); // child will not read from the pipe
        if(dup2(fd[1], STDOUT_FILENO) == -1) { perror("dup2"); close(fd[1]);  exit(EXIT_FAILURE);}
        close(fd[1]); // its been redirected to stdout
        // exec 
        if(execlp(worker_path, worker_path, src, trgt, fname, op, NULL)) { perror("exec"); exit(EXIT_FAILURE); }
    }
    // *pid > 0 : parent
    close(fd[1]); // parent will read from the pipe
    return fd[0];
}

int call_worker(SI_node *node, worker_stats *wstats, const char *worker_path, const char *src, const char *trgt, const char *fname, operation op, PFD_info *pfdi, struct pollfd *pfds, int sync_command)
{
    char *op_str = op == FULL ? "FULL" : op == ADDED ? "ADDED" : op == MODIFIED ? "MODIFIED" : "DELETED";
    if(wstats->active_workers < wstats->max_workers)
    {
        // Run worker
        pid_t pid;
        int fd = exec_worker(worker_path, src, trgt, fname, op_str, &pid);
        if(fd == -1) return -1;
        // Update the wstats 
        int v = add_pfd(pfdi, pfds, fd); // add pfd adds the fd on pfd array and returns the position
                                        // the position will be the index in the other wstat arrays
        wstats->worker_PIDs[v] = pid;
        wstats->si_node[v] = node;
        wstats->ops[v] = op;
        wstats->sync_command[v] = sync_command;
        ++wstats->active_workers;
        // Update the si_node
        ++node->active_workers; // workers that do any syncing job on that source folder
        return v;
    }
    else
    {   // Queue worker 
        if(wq_queue_worker(wstats->wq, src, trgt, fname, op, sync_command, node))
            return -1;
        ++node->queued_workers;
        return -2; // -2 incdicates that a worked was queued
    }
}

void sigchld_handler(int sig)
{
    pid_t pid;
    int v;
    while((pid = waitpid(-1, &v, WNOHANG)) > 0) // collects all the children that have terminated
    {
        if (WIFEXITED(v) && WEXITSTATUS(v) == 0) 
        {   // structures are updated when exec_report is received
            // child <pid> terminated normaly
            ;

        } else 
        {
            // child terminated unexpectedly
            fprintf(stderr, "Worker %d terminated unexpectedly\n", pid);
        }
    }
}

int main(int argc, char *argv[])
{
    // Arguments
    if(argc != 7)
    {
        fprintf(stderr, "Usage: ./fss_manager -l <manager_logfile> -c <config_file> -n <worker_limit>\n");
        return 1;
    }
    if(strcmp(argv[1], "-l") != 0 || strcmp(argv[3], "-c") != 0 || strcmp(argv[5], "-n") != 0)
    {
        fprintf(stderr, "Usage: ./fss_manager -l <manager_logfile> -c <config_file> -n <worker_limit>\n");
        return 1;
    }
    char *manager_logfile = argv[2];
    char *config_file = argv[4]; 

    int worker_limit = atoi(argv[6]);
    if(worker_limit <= 0)
        worker_limit = DEFAULT_WORKER_LIMIT; // 5
     
    // Named pipes
    unlink(FSS_IN_PIPE); // make sure they are empty
    unlink(FSS_OUT_PIPE);

    if(mkfifo(FSS_IN_PIPE, 0666) == -1) { perror("mkfifo"); exit(EXIT_FAILURE); } // create the named pipes
    if(mkfifo(FSS_OUT_PIPE, 0666) == -1) { perror("mkfifo"); exit(EXIT_FAILURE); }

    int fss_in = open(FSS_IN_PIPE, O_RDWR);
    if(fss_in == -1) { perror("open"); exit(EXIT_FAILURE); }

    int fss_out = open(FSS_OUT_PIPE, O_RDWR);
    if(fss_out == -1) { perror("open");  exit(EXIT_FAILURE); }

    FILE *config = fopen(config_file, "r");
    if(!config) { perror("fopen"); exit(EXIT_FAILURE); }

    FILE *logfile = fopen(manager_logfile, "w"); // overwrite if exists 
    if(!logfile) { perror("fopen"); exit(EXIT_FAILURE); }
    
    worker_stats wstats = {NULL, worker_limit, 0, NULL, NULL, NULL, NULL};

    wstats.worker_PIDs = malloc(wstats.max_workers * sizeof(pid_t));
    if(!wstats.worker_PIDs){ perror("malloc"); exit(EXIT_FAILURE); }
    wstats.sync_command = malloc(wstats.max_workers * sizeof(int));
    if(!wstats.sync_command) { perror("malloc"); exit(EXIT_FAILURE); }
    for(int i = 0; i < wstats.max_workers; ++i)
        wstats.worker_PIDs[i] = -1;

    wstats.si_node = malloc(wstats.max_workers * sizeof(SI_node *));
    if(!wstats.si_node) { perror("malloc"); exit(EXIT_FAILURE); }
    wstats.wq = wq_create(); 
    if(!wstats.wq)
        exit(EXIT_FAILURE);

    wstats.ops = malloc(wstats.max_workers * sizeof(operation));
    if(!wstats.ops) { perror("malloc"); exit(EXIT_FAILURE); }

    int extra_fds[2];
    int i_fd = inotify_init();
    if(i_fd< 0)
    {
        perror("inotify");
        exit(EXIT_FAILURE);
    }
    extra_fds[0] = i_fd;
    extra_fds[1] = fss_in; // for console input 
    
    struct pollfd *pfds;
    PFD_info *pfdi;
    pfd_init(&pfdi, &pfds, extra_fds, wstats.max_workers);
    

    // handle sigchild signal
    struct sigaction sa;
    sa.sa_flags = SA_RESTART;
    sa.sa_handler = sigchld_handler;
    sigfillset(&(sa.sa_mask));      // block signals while running the handler 
    sigaction(SIGCHLD, &sa, NULL);


    char buffer[2*PATH_MAX + 2]; // 2*path max + 1 space + \n 
    char source[PATH_MAX], target[PATH_MAX];

    // Create the sync_info_mem_store
    SI *si = NULL;
    int v = si_create(&si);
    if(v == -1) exit(EXIT_FAILURE);

    while(fgets(buffer, sizeof(buffer), config))
    {
        if(sscanf(buffer, "%s %s", source, target) == 2)
        {
            // start a worker
            SI_node *node = si_push(si, source, target, 1, 0, 0, 0, (time_t)-1);
            char time_str[30]; time_to_string(time(NULL), time_str);
            fprintf(stdout, "[%s] Added directory: %s -> %s\n", time_str, source, target);
            fprintf(logfile, "[%s] Added directory: %s -> %s\n", time_str, source, target);
            int worker_index = call_worker(node, &wstats, "./worker", source, target, "ALL", FULL, pfdi, pfds, 0);
            if(worker_index == -1) // if worker is -2 then is queued
            {
                fprintf(stderr, "error starting worker\n");
            }
            int wd = inotify_add_watch(i_fd, source, IN_CREATE | IN_MODIFY | IN_DELETE);
            if(wd < 0)
            {
                perror("inotify watch");
                break;
            }
            time_to_string(time(NULL), time_str);
            fprintf(stdout, "[%s] Monitoring started for %s\n", time_str, source);
            fprintf(logfile, "[%s] Monitoring started for %s\n", time_str, source);

            si_node_set_wd(node, wd);
        }
        else
        {
            fprintf(stderr, "error parsing config file\n");
        }
    }
    fclose(config);
    int event_buf_sz = BUF;
    char *event_buf = malloc(event_buf_sz*sizeof(char)); // buffer for inotify events, exec reports and console input
    char msg_buf[BUF]; // buffer for messages to fss_out 

    int shutting_down = 0, remaining_message = 0; // if the remaining_message is 1 then the manager has already sent the "Processing remaining queued tasks." message.
    int break_flag = 0;
    while(1)
    {
        if(break_flag) break;
        int poll_num = poll_n(pfdi);
        if((poll(pfds, poll_num, -1)) < 0)
        {
            if(errno == EINTR) continue;
            else { perror("poll"); break; }
        }
            
        for(int i = 0; i < poll_num; ++i)
        {
            if(pfds[i].fd == -1) continue;

            if(pfds[i].revents & POLLIN)
            {
                memset(event_buf, 0, event_buf_sz);
                if(i < wstats.max_workers) // // //    WORKER   // // //
                {
                    ssize_t l, read_bytes=0;
                    while(strstr(event_buf, "EXEC_REPORT_END") == NULL){
                        if(read_bytes >= event_buf_sz)
                        {
                            event_buf_sz *= 2;
                            event_buf = realloc(event_buf, event_buf_sz);
                            if(!event_buf) { perror("realloc"); exit(EXIT_FAILURE); }
                            memset(event_buf+read_bytes, 0, event_buf_sz-read_bytes);
                        }
                        l = myread(pfds[i].fd, event_buf+read_bytes, event_buf_sz-read_bytes); // handles the EINTR error
                        if (l < 0) { perror("read"); exit(EXIT_FAILURE); }
                        read_bytes += l;
                    }

                    char time_str[30]; time_to_string(time(NULL), time_str);
                    char *op_str = wstats.ops[i] == FULL ? "FULL" : wstats.ops[i] == ADDED ? "ADDED" : wstats.ops[i] == MODIFIED ? "MODIFIED" : "DELETED";
                    
                    // parse the event
                    char *ptr = strstr(event_buf, "STATUS: ");
                    char status[10];
                    sscanf(ptr , "STATUS: %9s", status);
                    ptr = strstr(event_buf, "DETAILS: File: ");

                    // find the node
                    SI_node *node = wstats.si_node[i];
                    int error_count = wstats.si_node[i]->error_count;
                    if(ptr) // Then it was an one file operation (by inotify)
                    {
                        char file[PATH_MAX];
                        sscanf(ptr, "DETAILS: File: %s", file);
                        ptr = strstr(event_buf, "ERRORS:\n");
                        ptr += strlen("ERRORS:\n");
                        char error_buffer[BUF];              
                        sscanf(ptr, "%4095[^\n]", error_buffer);
                        char *err = strstr(error_buffer, ": "); err += 2; // discard "- File: "
                        if(!strcmp(error_buffer, "EXEC_REPORT_END"))
                        {
                            fprintf(logfile, "[%s] [%s] [%s] [%d] [%s] [%s] [File: %s]\n", time_str, wstats.si_node[i]->source_dir, wstats.si_node[i]->target_dir, wstats.worker_PIDs[i], op_str, status, file);
                        }
                        else
                        {
                            ++error_count; // only one can be
                            fprintf(logfile, "[%s] [%s] [%s] [%d] [%s] [%s] [File: %s - %s]\n", time_str, wstats.si_node[i]->source_dir, wstats.si_node[i]->target_dir, wstats.worker_PIDs[i], op_str, status, file, err);
                        }

                    }
                    else // it was a full operation
                    { // this is the only place where the buffer may be exceeded

                        ptr = strstr(event_buf, "DETAILS: ");
                        int copied, skipped;
                        sscanf(ptr, "DETAILS: %d files copied, %d skipped", &copied, &skipped);
                        ptr = strstr(event_buf, "ERRORS:\n");
                        ptr += strlen("ERRORS:\n");
                        char error_buffer[BUF];
                        sscanf(ptr, "%4095[^\n]", error_buffer);
                        while(strcmp(error_buffer, "EXEC_REPORT_END") != 0)
                        {
                            ++error_count;
                            ptr += strlen(error_buffer) + 1;
                            sscanf(ptr, "%4095[^\n]", error_buffer);
                        }
                        if(skipped > 0)
                            fprintf(logfile, "[%s] [%s] [%s] [%d] [%s] [%s] [%d files copied, %d skipped]\n", time_str, wstats.si_node[i]->source_dir, wstats.si_node[i]->target_dir, wstats.worker_PIDs[i], op_str, status, copied, skipped);
                        else
                            fprintf(logfile, "[%s] [%s] [%s] [%d] [%s] [%s] [%d files copied]\n", time_str, wstats.si_node[i]->source_dir, wstats.si_node[i]->target_dir, wstats.worker_PIDs[i], op_str, status, copied);
                        if(wstats.sync_command[i] == 1)
                        {
                            char time_str[30]; time_to_string(time(NULL), time_str);
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Sync completed %s -> %s Errors:%d\n", time_str, wstats.si_node[i]->source_dir, wstats.si_node[i]->target_dir, error_count);
                            fprintf(stdout, "%s", msg_buf);
                            fprintf(logfile, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                        }
                    }
                    
                    
                    node->error_count = error_count;
                    node->last_sync_time = time(NULL);
                    --node->active_workers;
                    
                    
                    // Update all structrues
                    // Remove worker from structures
                    --wstats.active_workers;
                    release_pfd(pfdi, &pfds, i); // also closes the fd
                    wstats.worker_PIDs[i] = -1;
                    
                    
                    
                    // Check if we need to start a new worker
                    if(wstats.wq->nodes > 0)
                    {
                        if(shutting_down && remaining_message)
                        {
                            char time_str[30]; time_to_string(time(NULL), time_str);
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Processing remaining queued tasks.\n", time_str);
                            fprintf(stdout, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf));
                            remaining_message = 0;
                        }
                        // start a new worker
                        WQ_node *head = wstats.wq->head;
                        SI_node *si_node_of_queued_worker = wstats.wq->head->si_node;
                        int worker_index = call_worker(si_node_of_queued_worker, &wstats, "./worker", head->src, head->trgt, head->fname, head->op, pfdi, pfds, head->sync_command);
                        if(worker_index == -1) fprintf(stderr, "error starting worker\n");
                        wq_dequeue_worker(wstats.wq);
                        --si_node_of_queued_worker->queued_workers;
                    }
                    if(wstats.active_workers == 0 && shutting_down) // if there were in queue some of them would have been called
                    {
                        char time_str[30]; time_to_string(time(NULL), time_str);
                        snprintf(msg_buf, sizeof(msg_buf), "[%s] Manager shutdown complete.\n", time_str);
                        fprintf(stdout, "%s", msg_buf);
                        mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                        break_flag = 1;
                        break;
                    }
                    
                }
                else if(i == wstats.max_workers) // // //   INOTIFY    // // //
                {
                    memset(event_buf, 0, event_buf_sz);
                    ssize_t l = myread(pfds[i].fd, event_buf, event_buf_sz);
                    if(l < 0) { perror("read"); exit(EXIT_FAILURE); }
                    struct inotify_event *event;
                    
                    // start a worker for the change (for one file)
                    
                    char *p = event_buf;
                    while(p < event_buf + l)
                    {
                        event = (struct inotify_event *)p;
                        SI_node *node = si_find_wd(si, event->wd);
                        if(!node) break; // this should never happen
                        char fpath[PATH_MAX];
                        snprintf(fpath, sizeof(fpath), "%s/%s", node->source_dir, event->name);
                        operation op = UNUSED;
                        if(event->mask & IN_CREATE)
                        {
                            op = ADDED;
                        }
                        if(event->mask & IN_MODIFY)
                        {
                            op = MODIFIED;
                        }
                        if(event->mask & IN_DELETE)
                        {
                            op = DELETED;
                        }
                        if(op != UNUSED)
                        {
                            int worker_index = call_worker(node, &wstats, "./worker", node->source_dir, node->target_dir, event->name, op, pfdi, pfds, 0);
                            if(worker_index == -1) fprintf(stderr, "error starting worker\n");
                        }
                        p += event->len + sizeof(struct inotify_event);
                    }
                    

                }
                else                             // // //   CONSOLE  // // //
                {

                    memset(event_buf, 0, event_buf_sz);
                    memset(msg_buf, 0, sizeof(msg_buf));

                    ssize_t total_read = 0;
                    ssize_t l;
                    do {
                        l = myread(pfds[i].fd, event_buf + total_read, event_buf_sz - total_read);
                        if (l < 0) { perror("read"); exit(EXIT_FAILURE); }
                        total_read += l;
                    } while (event_buf[total_read - 1] != '\0' && total_read < (ssize_t)(event_buf_sz));
                    if (total_read == 0) break;
                    fprintf(stderr,"%s", event_buf);
                    // parse command add <source> <target>
                    char *command = strtok(event_buf, " \n");
                    if(!command)
                    {
                        fprintf(stderr, "error parsing command\n");
                        mywrite(fss_out, "error parsing command\n", 23);
                        continue;
                    }
                    if(!strcmp(command, "add")) // ADD 
                    {
                        char *src = strtok(NULL, " \n");
                        char *trgt = strtok(NULL, " \n");
                        if(!src || !trgt)
                        {
                            fprintf(stderr, "error parsing command\n");
                            mywrite(fss_out, "error parsing command\n", 23);
                            continue;
                        }
                        // add <src> <trgt>
                        SI_node *node = si_find_source(si, src);

                        if(!node) // src not in sync_info
                        {
                            // add to sync_info
                            node = si_push(si, src, trgt, 1, 0, 0, 0, (time_t)-1);
                            char time_str[30]; time_to_string(time(NULL), time_str);

                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Added directory: %s -> %s\n", time_str, src, trgt);
                            fprintf(stdout, "%s", msg_buf);
                            fprintf(logfile, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf));

                            if(!node)
                            {
                                fprintf(stderr, "error adding to sync_info\n");
                                continue;
                            }
                            // start a worker
                            int worker_index = call_worker(node, &wstats, "./worker", src, trgt, "ALL", FULL, pfdi, pfds, 0);
                            if(worker_index == -1) fprintf(stderr, "error starting worker\n");
                            
                            // add inotify watch
                            int wd = inotify_add_watch(i_fd, src, IN_CREATE | IN_MODIFY | IN_DELETE);
                            if(wd < 0)
                            {
                                perror("inotify watch");
                                break;
                            }
                            si_node_set_wd(node, wd);
                            time_to_string(time(NULL), time_str);
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Monitoring started for %s\n", time_str, src); // leave 1 byte for \0
                            fprintf(stdout, "%s", msg_buf);
                            fprintf(logfile, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);

                        }
                        else
                        {
                            // source in sync_info
                            if(node->status == 1)
                            {
                                // src is already monitored
                                char time_str[30];
                                time_to_string(time(NULL), time_str);
                                snprintf(msg_buf, sizeof(msg_buf), "[%s] Already in queue: %s\n", time_str, src);
                                fprintf(stdout, "%s", msg_buf);
                                mywrite(fss_out, msg_buf, strlen(msg_buf)+1); // only in screen
                            }
                            else
                            {
                                if(strcmp(node->target_dir, trgt) != 0)
                                {
                                    // src is in sync_info but with different target
                                    continue; // the command is discarded
                                }
                                // src is in sync_info but inactive
                                node->status = 1;
                                // start a worker
                                int worker_index = call_worker(node, &wstats, "./worker", src, trgt, "ALL", FULL, pfdi, pfds, 0);
                                if(worker_index == -1) fprintf(stderr, "error starting worker\n");
                                // add inotify watch
                                int wd = inotify_add_watch(i_fd, src, IN_CREATE | IN_MODIFY | IN_DELETE);
                                if(wd < 0)
                                {
                                    perror("inotify watch");
                                    break;
                                }
                                si_node_set_wd(node, wd);

                                char time_str[30]; time_to_string(time(NULL), time_str); // added directory msg even if it was already in sync_info
                                snprintf(msg_buf, sizeof(msg_buf), "[%s] Added directory: %s -> %s\n", time_str, src, trgt);
                                fprintf(stdout, "%s", msg_buf);
                                fprintf(logfile, "%s", msg_buf);
                                mywrite(fss_out, msg_buf, strlen(msg_buf));

                                snprintf(msg_buf, sizeof(msg_buf), "[%s] Monitoring started for %s\n", time_str, src);
                                fprintf(stdout, "%s", msg_buf);
                                fprintf(logfile, "%s", msg_buf);
                                mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                            }
                        }
                    }
                    else if(!strcmp(command, "cancel"))
                    {
                        char *src = strtok(NULL, " \n");
                        if(!src)
                        {
                            fprintf(stderr, "error parsing command\n");
                            mywrite(fss_out, "error parsing command\n", 23);
                            continue;
                        }

                        // cancel <src>
                        SI_node *node = si_find_source(si, src);
                        if(!node || node->status == 0)
                        {

                            // src not in sync_info or not monitored
                            char time_str[30]; time_to_string(time(NULL), time_str);
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Directory not monitored: %s\n", time_str, src);
                            fprintf(stdout, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                        }
                        else
                        {
                            node->status = 0;
                            inotify_rm_watch(i_fd, node->wd);
                            node->wd = -1;
                            char time_str[30]; time_to_string(time(NULL), time_str);
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Monitoring stopped for %s\n", time_str, src);
                            fprintf(stdout, "%s", msg_buf);
                            fprintf(logfile, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                        }

                    }
                    else if(!strcmp(command, "status"))
                    {
                        char *src = strtok(NULL, " \n");
                        if(!src)
                        {
                            fprintf(stderr, "error parsing command\n");
                            mywrite(fss_out, "error parsing command\n", 23);
                            continue;
                        }

                        // status <src>
                        char time_str[30]; time_to_string(time(NULL), time_str);

                        SI_node *node = si_find_source(si, src);
                        if(!node)
                        {
                            // src not in sync_info
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Directory not monitored: %s\n", time_str, src);
                            fprintf(stdout, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                        }
                        else
                        {
                            char time_str[30]; time_to_string(time(NULL), time_str);
                            char last_sync[30]; time_to_string(node->last_sync_time, last_sync);
                            char *status_str = node->status == 1 ? "Active" : "Inactive"; 
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Status requested for %s\nDirectory: %s\nTarget: %s\nLast Sync: %s\nErrors: %d\nStatus: %s\n", time_str, src, node->source_dir, node->target_dir, last_sync, node->error_count, status_str);
                            fprintf(stdout, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                        }

                    }
                    else if(!strcmp(command, "sync"))
                    {
                        char *src = strtok(NULL, " \n");
                        if(!src)
                        {
                            fprintf(stderr, "error parsing command\n");
                            mywrite(fss_out, "error parsing command\n", 23);
                            continue;
                        }

                        SI_node *node = si_find_source(si, src);
                        if(!node)
                        {
                            fprintf(stderr, "error parsing command\n");
                            mywrite(fss_out, "error parsing command\n", 23);
                            continue;
                        }
                        // node should exists
                        if(node->active_workers > 0 || node->queued_workers > 0)
                        {
                            char time_str[30]; time_to_string(time(NULL), time_str);
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Sync already in progress %s\n", time_str, src);
                            fprintf(stdout, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                        }
                        else 
                        {
                            // start a worker and monitor
                            char time_str[30]; time_to_string(time(NULL), time_str);
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Syncing directory: %s -> %s\n", time_str, src, node->target_dir);
                            fprintf(stdout, "%s", msg_buf);
                            fprintf(logfile, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf));

                            int worker_index = call_worker(node, &wstats, "./worker", node->source_dir, node->target_dir, "ALL", FULL, pfdi, pfds, 1);
                            if(worker_index == -1) fprintf(stderr, "error starting worker\n");
                            if(node->status == 0)  // if it is inactive make it active
                            {
                                node->status = 1;
                                // add inotify watch
                                int wd = inotify_add_watch(i_fd, node->source_dir, IN_CREATE | IN_MODIFY | IN_DELETE);
                                if(wd < 0)
                                {
                                    perror("inotify watch");
                                    break;
                                }
                                si_node_set_wd(node, wd);
                            }
                        }



                    }
                    else if(!strcmp(command, "shutdown"))
                    {
                        char time_str[30]; time_to_string(time(NULL), time_str);
                        snprintf(msg_buf, sizeof(msg_buf), "[%s] Shutting down manager...\n", time_str);
                        fprintf(stdout, "%s", msg_buf);
                        mywrite(fss_out, msg_buf, strlen(msg_buf));

                        // remove fss_in from poll
                        pfds[wstats.max_workers+1].fd = -1;
                        pfds[i].events = 0;

                        // rm inotify watches
                        SI_node *node = si->head;
                        while(node)
                        {
                            if(node->wd != -1)
                            {
                                inotify_rm_watch(i_fd, node->wd);
                                node->wd = -1;
                            }
                            node = node->next;
                        }                        
                        close(i_fd); // close inotify
                        pfds[wstats.max_workers].fd = -1;  // inotify fd
                        pfds[wstats.max_workers].events = 0;
                        
                        
                        time_to_string(time(NULL), time_str);
                        snprintf(msg_buf, sizeof(msg_buf), "[%s] Waiting for all active workers to finish.\n", time_str);
                        fprintf(stdout, "%s", msg_buf);
                        mywrite(fss_out, msg_buf, strlen(msg_buf));
                        
                        shutting_down = 1;
                        if(wstats.active_workers == 0) // that also means that there no queued workers
                        {
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Processing remaining queued tasks.\n", time_str);
                            fprintf(stdout, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf));

                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Manager shutdown complete.\n", time_str);
                            fprintf(stdout, "%s", msg_buf);

                            mywrite(fss_out, msg_buf, strlen(msg_buf)+1);
                            break_flag = 1;
                            break;
                        }
                        else if(wstats.wq->nodes == 0) // there are only active workers but not queued tasks
                        {
                            snprintf(msg_buf, sizeof(msg_buf), "[%s] Processing remaining queued tasks.\n", time_str);
                            fprintf(stdout, "%s", msg_buf);
                            mywrite(fss_out, msg_buf, strlen(msg_buf));
                        }
                        else remaining_message = 1; // the message will be sent when a worker finishes so
                                                    // queued tasks will start to be processed 
                    }

                }
            }
        } 

    }

    // close named pipes
    close(fss_in);
    close(fss_out);

    pfd_destroy(pfdi, pfds);
    si_destroy(si);
    wq_destroy(wstats.wq);

    fclose(logfile);
    free(event_buf);
    free(wstats.worker_PIDs);
    free(wstats.sync_command);
    free(wstats.si_node);
    free(wstats.ops);
    // wq free

    return 0;
}