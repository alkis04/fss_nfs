#include "sockets_module.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

void sigchld_handler (int sig) {
	while (waitpid(-1, NULL, WNOHANG) > 0);
}

int connect_to(char *ip, int port)
{
    int sock;
    struct sockaddr_in server;
    struct sockaddr *serverptr = (struct sockaddr*)&server;
    struct hostent *rem_ptr;
    struct hostent rem;
    char buf[1024];
    int herr;
    /* Create socket */
    if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0)
    { perror("socket"); return -1; }
    /* Find server address */
    if ((gethostbyname_r(ip, &rem, buf, sizeof(buf), &rem_ptr, &herr)) != 0 || rem_ptr == NULL)  // _r for thread safety
    { herror("gethostbyname_r");  close(sock); return -1; }
    server.sin_family = AF_INET;       /* Internet domain */
    memcpy(&server.sin_addr, rem_ptr->h_addr, rem_ptr->h_length);
    server.sin_port = htons(port);         /* Server port */
    /* Initiate connection */
    if (connect(sock, serverptr, sizeof(server)) < 0)
    { perror("connect"); close(sock); return -1;  }
    return sock;    
}

int open_socket(int port) // returns the socket, for console
{
    int sock, newsock;
    struct sockaddr_in server;
    struct sockaddr *serverptr=(struct sockaddr *)&server;
    signal(SIGCHLD, sigchld_handler);

    /* Create socket */
    if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0)
        perror("socket");
    server.sin_family = AF_INET;       /* Internet domain */
    server.sin_addr.s_addr = htonl(INADDR_ANY);
    server.sin_port = htons(port);      /* The given port */
    if (bind(sock, serverptr, sizeof(server)) < 0) /* Bind socket to address */ 
        perror("bind");
    if (listen(sock, 5) < 0) perror("listen"); /* Listen for connections */ 

    if ((newsock = accept(sock, NULL, NULL)) < 0) perror("accept");
    return newsock; // return the socket for console
}
