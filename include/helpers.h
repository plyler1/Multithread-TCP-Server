#ifndef HELPERS_H
#define HELPERS_H

#include "server.h"

void read_poll(char *poll);
int strlen_delim(const char *src, char delimiter);
void handle_int(int server_fd);
void free_pollArr(void);
char* get_voteCnts(int pollIndex, int *length);
char* build_pollLine(int pollIndex, int responded, int *length);
int user_t_comparator(const void* s1, const void* s2);
void user_t_printer(void* data, void* fp);
void user_t_deleter(void* data);
void DeleteUserList(list_t** list);
int FindInList(list_t* list, char *client, user_t *user);

#endif