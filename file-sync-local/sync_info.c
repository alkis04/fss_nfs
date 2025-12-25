#include "sync_info.h"

#include <stdlib.h>
#include <string.h>

int si_create(SI **si)
{
    *si = malloc(sizeof(SI));
    if(!*si)
    {
        return -1;
    }

    (*si)->num_monitored= 0;
    (*si)->head = NULL; 
    return 1;
}

SI_node *si_push(SI *si, const char *source_dir, const char *target_dir, int status, int active_workers, int queued_workers, int error_count, time_t t)
{
    SI_node *si_node = malloc(sizeof(SI_node));
    if(!si_node)
    {
        return NULL;
    }
    size_t l = strlen(source_dir);
    si_node->source_dir = malloc(l*sizeof(char) + 1);
    if(!si_node->source_dir)
    {
        free(si_node);
        return NULL; 
    }
    strcpy(si_node->source_dir, source_dir);
    l = strlen(target_dir);
    si_node->target_dir= malloc(l*sizeof(char) + 1);
    if(!si_node->target_dir)
    {
        free(si_node->source_dir);
        free(si_node);
        return NULL;
    }

    strcpy(si_node->target_dir, target_dir);
    si_node->status = status;
    si_node->active_workers = active_workers;
    si_node->queued_workers = queued_workers;
    si_node->error_count = error_count;
    si_node->last_sync_time = t;
    si_node->wd = -1;
    
    // link the new node with the head of the list
    si_node->next = si->head;
    si->head = si_node;

    return si_node;
}


SI_node *si_find_source(SI *si, char *source_dir)
{
    SI_node *node = si->head;

    while(node && strcmp(node->source_dir, source_dir))
    {
        node = node->next;
    }

    if(!node) return NULL;
    else return node;
}

SI_node *si_find_wd(SI *si, int wd)
{
    SI_node *node = si->head;

    while(node && node->wd != wd)
    {
        node = node->next;
    }

    if(!node) return NULL;
    else return node;
}

void si_node_set_wd(SI_node *si_node, int wd)
{
    si_node->wd = wd;
}

void si_destroy(SI *si)
{
    SI_node *node = si->head;
    while(node)
    {
        SI_node *next = node->next;
        free(node->source_dir);
        free(node->target_dir);
        free(node);
        node = next;
    }

    free(si);
}
