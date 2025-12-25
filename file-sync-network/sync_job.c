#include "sync_job.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

syncJob *createJob(char *source_name,char *source_ip, int source_port, char *target_name, char *target_ip, int target_port)
{
    syncJob *job = malloc(sizeof(syncJob));
    if(!job) { perror("malloc"); exit(EXIT_FAILURE); }

    strncpy(job->source_name, source_name, PATH_MAX);
    strncpy(job->source_ip, source_ip, INET_ADDRSTRLEN);
    job->source_port = source_port;
    strncpy(job->target_name, target_name, PATH_MAX);
    strncpy(job->target_ip, target_ip, INET_ADDRSTRLEN);
    job->target_port = target_port;

    return job;
}