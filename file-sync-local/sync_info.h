#ifndef SYNC_INFO_H
#define SYNC_INFO_H

#include <time.h>

struct sync_info_node {
    char *source_dir;
    char *target_dir;
    int status;
    int active_workers; // active workers on (source, target) 
    int queued_workers; // workers that are in queue and will work to  this (source, target)
    int error_count;
    int wd;
    time_t last_sync_time;

    struct sync_info_node *next;
};

struct sync_info_head {
    int num_monitored; // number of folders that are monitored and are in pfds array
    struct sync_info_node *head;
};


typedef struct sync_info_node SI_node;
typedef struct sync_info_head SI;

int si_create(SI **si);

// adds a new node and links it with the rest
SI_node *si_push(SI *si, const char *source_dir, const char *target_dir, int status, int active_worker, int queued_workers, int error_count, time_t t);

void si_node_set_wd(SI_node *si_node, int wd);

// search for an entry with a specific source dir
SI_node *si_find_source(SI *si, char *source_dir);

// search for an entry with a specific wd
SI_node *si_find_wd(SI *si, int wd);

void si_destroy(SI *si);

#endif // SYNC_INFO_H