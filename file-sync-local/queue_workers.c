#include "queue_workers.h"

#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

WQ* wq_create()
{
    WQ *wq = malloc(sizeof(WQ));
    if(!wq) { perror("malloc"); return NULL; }
    wq->nodes = 0;
    wq->head = NULL;
    wq->tail = NULL;
    return wq;
}


int wq_queue_worker(WQ *wq, const char *src, const char *trgt, const char *fname, operation op, int sync_command, SI_node *si_node)
{
    WQ_node *node = malloc(sizeof(WQ_node));
    if(!node) { perror("malloc"); return -1; }
    
    size_t l = strlen(src);
    node->src = malloc(l*sizeof(char) + 1);
    if(!node->src) { free(node); perror("malloc"); return -1; }
    strcpy(node->src, src);

    l = strlen(trgt);
    node->trgt = malloc(l*sizeof(char) + 1);
    if(!node->trgt) { free(node->src); free(node); perror("malloc"); return -1; }
    strcpy(node->trgt, trgt);

    l = strlen(fname);
    node->fname = malloc(l*sizeof(char) + 1);
    if(!node->fname) { free(node->trgt); free(node->src); free(node); perror("malloc"); return -1; }
    strcpy(node->fname, fname);

    node->op = op;
    node->sync_command = sync_command;

    node->si_node = si_node;

    node->next = NULL;
    if(wq->nodes == 0)
    {
        wq->head = node;
        wq->tail = node;
    }
    else
    {
        wq->tail->next = node;
        wq->tail = node;
    }

    ++wq->nodes;
    return 0;
}

void wq_dequeue_worker(WQ *wq)
{
    WQ_node *node = wq->head;
    wq->head = node->next;

    free(node->src);
    free(node->trgt);
    free(node->fname);
    free(node);

    --wq->nodes;
    if(wq->nodes == 0)
    {
        wq->head = NULL;
        wq->tail = NULL;
    }
}

void wq_destroy(WQ *wq)
{
    WQ_node *node = wq->head;
    while(node)
    {
        WQ_node *next = node->next;
        free(node->src);
        free(node->trgt);
        free(node->fname);
        free(node);

        node = next;
    }
    free(wq);
}