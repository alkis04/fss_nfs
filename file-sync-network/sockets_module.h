#ifndef _SOCKETS_MODULE_H
#define _SOCKETS_MODULE_H 

#include <sys/types.h>	     
#include <sys/socket.h>	     
#include <sys/socket.h>	     
#include <netdb.h>	         
#include <netinet/in.h>	     

int connect_to(char *ip, int port);
int open_socket(int port); // returns the socket (for console)

#endif