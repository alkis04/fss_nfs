#ifndef _SYNC_JOB_H
#define _SYNC_JOB_H

#include <netinet/in.h>
#include <limits.h>

typedef struct {
    char source_name[PATH_MAX];
    char source_ip[INET_ADDRSTRLEN];
    int source_port;
    char target_name[PATH_MAX];
    char target_ip[INET_ADDRSTRLEN];
    int target_port;
} syncJob; // one slot in the buffer


syncJob *createJob(char *source_name, char *source_ip, int source_port, char *target_name, char *target_ip, int target_port);


#endif