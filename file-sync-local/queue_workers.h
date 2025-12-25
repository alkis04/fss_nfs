#ifndef QUEUE_WORKERS_H
#define QUEUE_WORKERS_H

#include "sync_info.h"

typedef enum {
    UNUSED = 0,
    FULL,
    ADDED,
    MODIFIED,
    DELETED
} operation;

typedef struct WQ_node {
    char *src;
    char *trgt;
    char *fname;
    operation op;
    int sync_command;
    SI_node *si_node;

    struct WQ_node *next;
} WQ_node;


typedef struct {
    int nodes;

    WQ_node *head;
    WQ_node *tail;
} WQ; // worker queue



WQ* wq_create();
int wq_queue_worker(WQ *wq, const char *src, const char *trgt, const char *fname, operation op, int sync_command, SI_node *si_node);
void wq_dequeue_worker(WQ *wq);
void wq_destroy(WQ *wq);

#endif // QUEUE_WORKERS_H
