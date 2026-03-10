#include "helpers.h"
#include <pthread.h>
#include <signal.h>

void read_poll(char *poll)
{
    FILE *pollPtr;
    char *line = NULL;
    size_t len = 0;
    int index, textSize, numOptions, optionIndex;
    char *temp, *pos;
    
    if ((pollPtr = fopen(poll, "r")) == NULL)
        exit(2);

    // getline automatically allocates the appropriate amount of space for line
    for (index = 0; getline(&line, &len, pollPtr) != -1; index++)
    {
        // Reached end of file (not eof but just the last endline)
        if (*line == '\n')
        {
            free(line);
            break;
        }
        // Get length of question text and set pollArray
        textSize = strlen_delim(line, ';');
        temp = calloc(textSize + 1, sizeof(char));
        strncpy(temp, line, textSize);
        pollArray[index].question = temp;

        // Get number of positions in line
        pos = line + textSize + 1;
        numOptions = *pos - '0';
        pos += 2;

        // Get choices
        for (optionIndex = 0; optionIndex < numOptions; optionIndex++)
        {
            // Get option text
            textSize = strlen_delim(pos, ',');
            temp = calloc(textSize + 1, sizeof(char));
            strncpy(temp, pos, textSize);
            pollArray[index].options[optionIndex].text = temp;

            pos += textSize + 1;

            // Get vote count
            if (optionIndex + 1 < numOptions)
                textSize = strlen_delim(pos, ';');
            else
                textSize = strlen_delim(pos, '\n');
            temp = calloc(textSize + 1, sizeof(char));
            strncpy(temp, pos, textSize);
            pollArray[index].options[optionIndex].voteCnt = atoi(temp);
            free(temp);

            pos += textSize + 1;
        }

        // Set remaining choices text to NULL
        if (optionIndex != 4)
            while (optionIndex != 4)
            {
                pollArray[index].options[optionIndex].text = NULL;
                ++optionIndex;
            }

        // Frees line and sets it back to NULL for getline
        free(line);
        line = NULL;
    }

    printf("Server initialized with %d polls.\n", index);

    // Sets rest of pollArray questions to NULL but does not modify options
    // so we only check if a poll exists by seeing if question is NULL
    if (index != 32)
        while (index != 32)
        {
            pollArray[index].question = NULL;
            ++index;
        }

    fclose(pollPtr);
}

// strlen but with an added delimiter (does not count delimiter in length)
int strlen_delim(const char *src, char delimiter)
{
    if (src == NULL)
        return 0;

    int index, length = 0;

    for (index = 0; src[index] != '\0' && src[index] != delimiter; index++)
        length++;

    return length;
}

void handle_int(int server_fd)
{
    close(server_fd);
    node_t *curr = userList->head;
    user_t *temp;

    // Send SIGINT to all the open client sockets using pthread_kill
    while (curr != NULL)
    {
        temp = (user_t *) curr->data;
        if (temp->socket_fd >= 0)
        {
            pthread_kill(temp->tid, SIGINT);
            pthread_join(temp->tid, NULL);
        }
        curr = curr->next;
    }

    // Output state of server polls to STDOUT
    int index, optionIndex, numOptions;
    for (index = 0; index < 32; index++)
    {
        if (pollArray[index].question == NULL)
            break;
        numOptions = 0;
        printf("%s", pollArray[index].question);
        for (optionIndex = 0; optionIndex < 4; optionIndex++)
        {
            if (pollArray[index].options[optionIndex].text == NULL)
                break;
            numOptions++;
        }
        printf(";%d", numOptions);
        for (optionIndex = 0; optionIndex < numOptions; optionIndex++)
        {
            printf(";%s,%d", pollArray[index].options[optionIndex].text, 
                             pollArray[index].options[optionIndex].voteCnt);
        }
        printf("\n");
    }
    printf("\n");

    // Output linked list information to STDERR
    PrintLinkedList(userList, stderr);
    // Print curStats
    fprintf(stderr, "%d, %d, %d\n\n", curStats.clientCnt, curStats.threadCnt, 
                                                          curStats.totalVotes);

    free_pollArr();
    // Delete userList
    DeleteUserList(&userList);
}

// Free pollArray data
void free_pollArr(void)
{
    int index, optionIndex;
    for (index = 0; index < 32; index++)
    {
        if (pollArray[index].question != NULL)
        {
            free(pollArray[index].question);
            for (optionIndex = 0; optionIndex < 4; optionIndex++)
            {
                if (pollArray[index].options[optionIndex].text == NULL)
                    break;
                free(pollArray[index].options[optionIndex].text);
            }
        }
    }
}

char* get_voteCnts(int pollIndex, int *length)
{
    char *buffer;
    *length += 8;
    int index, digitIndex, votes;
    if (pollIndex / 10 > 0)
        *length += 2;
    else
        *length += 1;

    for (index = 0; index < 4; index++)
    {
        if (pollArray[pollIndex].options[index].text == NULL)
            break;
        *length += strlen(pollArray[pollIndex].options[index].text);
        votes = pollArray[pollIndex].options[index].voteCnt;
        for (digitIndex = 1; votes / 10 > 0; digitIndex++)
            votes = votes / 10;
        *length += 2 + digitIndex;
    }

    buffer = calloc(*length + 1, sizeof(char));
    // Put right line into buffer
    switch (index)
    {
        case 1:
            sprintf(buffer, "Poll %d - %s:%d\n", 
                            pollIndex, 
                            pollArray[pollIndex].options[0].text, 
                            pollArray[pollIndex].options[0].voteCnt);
            break;
        case 2: 
            sprintf(buffer, "Poll %d - %s:%d,%s:%d\n", 
                            pollIndex, 
                            pollArray[pollIndex].options[0].text, 
                            pollArray[pollIndex].options[0].voteCnt,
                            pollArray[pollIndex].options[1].text, 
                            pollArray[pollIndex].options[1].voteCnt);
            break;
        case 3:
            sprintf(buffer, "Poll %d - %s:%d,%s:%d,%s:%d\n", 
                            pollIndex, 
                            pollArray[pollIndex].options[0].text, 
                            pollArray[pollIndex].options[0].voteCnt,
                            pollArray[pollIndex].options[1].text, 
                            pollArray[pollIndex].options[1].voteCnt,
                            pollArray[pollIndex].options[2].text, 
                            pollArray[pollIndex].options[2].voteCnt);
            break;
        case 4:
            sprintf(buffer, "Poll %d - %s:%d,%s:%d,%s:%d,%s:%d\n", 
                            pollIndex, 
                            pollArray[pollIndex].options[0].text, 
                            pollArray[pollIndex].options[0].voteCnt,
                            pollArray[pollIndex].options[1].text, 
                            pollArray[pollIndex].options[1].voteCnt,
                            pollArray[pollIndex].options[2].text, 
                            pollArray[pollIndex].options[2].voteCnt,
                            pollArray[pollIndex].options[3].text, 
                            pollArray[pollIndex].options[3].voteCnt);
    }
    return buffer;
}

// Returns the length of one line of a formatted poll.
// Also dynamically allocates memory for buffer and puts
// poll line into that buffer
char* build_pollLine(int pollIndex, int responded, int *length)
{
    char *buffer;
    *length += 8;
    int index = -1;
    if (pollIndex / 10 > 0)
        *length += 2;
    else
        *length += 1;
    // Extra character added for endline and null character
    *length += strlen(pollArray[pollIndex].question) + 2;

    if (!responded)
    {
        index = 0;
        *length += 5 + strlen(pollArray[pollIndex].options[index].text);
        for (index = 1; index < 4; index++)
        {
            if (pollArray[pollIndex].options[index].text == NULL)
                break;
            *length += 4 + strlen(pollArray[pollIndex].options[index].text);
        }
    }

    buffer = malloc(*length);
    // Put right line into buffer
    switch (index)
    {
        // User responded to poll
        case -1:
            sprintf(buffer, "Poll %d - %s\n", 
                            pollIndex, pollArray[pollIndex].question);
            break;
        case 1:
            sprintf(buffer, "Poll %d - %s - 0:%s\n", 
                            pollIndex, pollArray[pollIndex].question,
                            pollArray[pollIndex].options[0].text);
            break;
        case 2: 
            sprintf(buffer, "Poll %d - %s - 0:%s, 1:%s\n", 
                            pollIndex, pollArray[pollIndex].question,
                            pollArray[pollIndex].options[0].text,
                            pollArray[pollIndex].options[1].text);
            break;
        case 3:
            sprintf(buffer, "Poll %d - %s - 0:%s, 1:%s, 2:%s\n", 
                            pollIndex, pollArray[pollIndex].question,
                            pollArray[pollIndex].options[0].text,
                            pollArray[pollIndex].options[1].text,
                            pollArray[pollIndex].options[2].text);
            break;
        case 4:
            sprintf(buffer, "Poll %d - %s - 0:%s, 1:%s, 2:%s, 3:%s\n", 
                            pollIndex, pollArray[pollIndex].question,
                            pollArray[pollIndex].options[0].text,
                            pollArray[pollIndex].options[1].text,
                            pollArray[pollIndex].options[2].text,
                            pollArray[pollIndex].options[3].text);
    }
    *length -= 1;
    return buffer;
}

int user_t_comparator(const void* s1, const void* s2) 
{
    const user_t *user1 = (user_t *) s1;
    const user_t *user2 = (user_t *) s2;

    return strcmp(user1->username, user2->username);
}

void user_t_printer(void* data, void* fp) 
{
    user_t *userPtr = (user_t *) data;
    FILE *filePtr = (FILE *) fp;
    fprintf(filePtr, "%s, %u", userPtr->username, userPtr->pollVotes);
}

void user_t_deleter(void* data) 
{
    if (data == NULL)
        return;

    user_t *userPtr = (user_t *) data;
    
    free(userPtr->username);
    free(userPtr);
}

void DeleteUserList(list_t** list) 
{
    if (*list == NULL)
        return;

    node_t *curr = (*list)->head, *next;

    while (curr != NULL)
    {
        next = curr->next;
        (*list)->deleter(curr->data);
        free(curr);
        curr = next;
    }
    
    free(*list);
}

/* Finds the client in the user list and stores the user information in the user
   pointer. Returns -1 if user is currently active, 0 if the user is not in the 
   list and 1 if the user is not currently active */
int FindInList(list_t* list, char *client, user_t *user) 
{
    int index;
    node_t *temp = list->head;
    user_t *temp_user;

    for (index = 0; index < list->length; ++index)
    {
        temp_user = (user_t *) temp->data;
        if (strcmp(temp_user->username, client) == 0)
        {
            if (temp_user->socket_fd >= 0)
                return -1;
            else
            {
                user = temp_user;
                return 1;
            }
        }
        temp = temp->next;
    }

    return 0;
}
