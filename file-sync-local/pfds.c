#include "pfds.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>

struct pfds_info {
    int current_monitored;
    int max_monitored;
    int stack_top;
    int *available; // a stack with the available positions
};

int pfd_init(PFD_info **pfdi, struct pollfd **pfds, int *extra_fds, int max_workers) // extra fds must be EXTRA_PFDS
{
    // Initizlize pfds info strcutre
    PFD_info *new_pfdi = malloc(sizeof(PFD_info));
    if(!new_pfdi)
    {
        perror("malloc");
        return -1;
    }
    new_pfdi->max_monitored = max_workers;  // excluding the extra
    new_pfdi->current_monitored = 0;
    new_pfdi->available = malloc((new_pfdi->max_monitored) * sizeof(int)); // the extra fds are not available
    if(!new_pfdi->available)
    {
        perror("malloc");
        free(new_pfdi);
        return -1;
    }
    
    for(int i = 0; i < new_pfdi->max_monitored; ++i)
    {
        new_pfdi->available[i] = new_pfdi->max_monitored - i - 1;
    }

    new_pfdi->stack_top = new_pfdi->max_monitored-1; 
    *pfdi = new_pfdi;

    // initialize pollfd
    struct pollfd *new_pfds = malloc(((*pfdi)->max_monitored + EXTRA_PFDS) * sizeof(struct pollfd));
    if(!new_pfds)
    {
        return -1;
    }

    // copy the extra fds at the end
    for(int i = 0; i < EXTRA_PFDS; ++i)
    {
        new_pfds[new_pfdi->max_monitored + i].fd = extra_fds[i];
        new_pfds[new_pfdi->max_monitored + i].events = POLLIN;
        new_pfds[new_pfdi->max_monitored + i].revents = 0;
    }

    for(int i = 0; i < new_pfdi->max_monitored; ++i)
    {
        new_pfds[i].fd = -1; 
        new_pfds[i].events = POLLIN;
        new_pfds[i].revents = 0;
    }

    *pfds = new_pfds;
    return 1;
}

int add_pfd(PFD_info *pfdi, struct pollfd *pfds, int fd)
{
    int v = pfdi->available[pfdi->stack_top];
    --pfdi->stack_top;
    ++pfdi->current_monitored;
    pfds[v].fd = fd;
    pfds[v].events = POLLIN;
    pfds[v].revents = 0;
    return v;
}


void release_pfd(PFD_info *pfdi, struct pollfd **pfds, int index_fd)
{
    close((*pfds)[index_fd].fd);
    (*pfds)[index_fd].fd = -1;
    ++pfdi->stack_top;
    pfdi->available[pfdi->stack_top] = index_fd;
    --pfdi->current_monitored;
}

int poll_n(PFD_info *pfdi)
{
    return pfdi->max_monitored+EXTRA_PFDS;
}

void pfd_destroy(PFD_info *pfdi, struct pollfd *pfds)
{
    for(int i = 0; i < pfdi->max_monitored; ++i) // in case of error
    {
        if(pfds[i].fd != -1) close(pfds[i].fd);
    }
    free(pfdi->available);
    free(pfdi);
    free(pfds);
}