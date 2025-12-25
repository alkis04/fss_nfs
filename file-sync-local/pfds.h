#ifndef PFDS_H
#define PFDS_H

#include <sys/poll.h>

#define EXTRA_PFDS 2 // extra positions for pipes and inotify fd

typedef struct pfds_info PFD_info;

// initializes the structure pfd_info
int pfd_init(PFD_info **pfdi, struct pollfd **pfds, int *extra_fds, int max_workers);

// adds a fd on the pfd array and returns the index that was inserted 
int add_pfd(PFD_info *pfdi, struct pollfd *pfds, int fd);
void release_pfd(PFD_info *pfdi, struct pollfd **pfds, int index_fd);

// returns the number of total positions in the pollfd array 
int poll_n(PFD_info *pfdi);

void pfd_destroy(PFD_info *pfdi, struct pollfd *pfds);

#endif // PFDS_H