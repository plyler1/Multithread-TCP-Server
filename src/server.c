#include "server.h"
#include "protocol.h"
#include <pthread.h>
#include <signal.h>
#include "helpers.h"
#include <semaphore.h>
#include <errno.h>

int listen_fd;
sem_t stats; /* Semaphore for the stats of the server */
sem_t list; /* Semaphore which locks the entire list */
sem_t poll_sem[32]; /* Semaphore which locks each index of the pollArray */
sem_t log_sem; /* Semaphore which locks the log file */
int sigint_flag;
FILE *logPtr;

void sigint_handler(int sig) {
    sigint_flag = 1;
}

int main(int argc, char *argv[]) {
    int opt;
    while ((opt = getopt(argc, argv, "h")) != -1) {
        switch (opt) {
            case 'h':
                fprintf(stderr, USAGE_MSG);
                exit(EXIT_FAILURE);
        }
    }

    // 3 positional arguments necessary
    if (argc != 4) {
        fprintf(stderr, USAGE_MSG);
        exit(EXIT_FAILURE);
    }
    unsigned int port_number = atoi(argv[1]);
    char * poll_filename = argv[2];
    char * log_filename = argv[3];

    run_server(port_number, poll_filename, log_filename);

    return 0;
}

// Initialize the server
int server_init(unsigned int server_port, char *poll, char *log) {
    int sockfd;
    struct sockaddr_in servaddr;

    // socket create and verification
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd == -1)
        exit(1);

    bzero(&servaddr, sizeof(servaddr));

    // assign IP, PORT
    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = htonl(INADDR_ANY);
    servaddr.sin_port = htons(server_port);

    int opt = 1;
    
    if(setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, (char *)&opt, sizeof(opt)) < 0)
    	exit(1); 

    // Binding newly created socket to given IP and verification
    if ((bind(sockfd, (SA*)&servaddr, sizeof(servaddr))) != 0)
        exit(1);

    // Now server is ready to listen and verification
    if ((listen(sockfd, 1)) != 0)
        exit(1);

    // Initialize Server Stats data structure
    curStats.clientCnt = 0;
    curStats.threadCnt = 0;
    curStats.totalVotes = 0;

    // Read in data from poll file
    read_poll(poll);

    // Open log file
    if ((logPtr = fopen(log, "w")) == NULL)
        exit(2);

    // Initialize an empty linked list
    userList = CreateList(&user_t_comparator, &user_t_printer, &user_t_deleter);

    // Initialize semaphores
    int index;
    sem_init(&stats, 0, 1);
    sem_init(&list, 0, 1);
    for (index = 0; index < 32; index++)
        sem_init(&poll_sem[index], 0, 1);
    sem_init(&log_sem, 0, 1);

    // Print a statement showing we finished initialization
    printf("Currently listening on port %u.\n", server_port);

    return sockfd;
}

void run_server(unsigned int server_port, char *poll, char *log) {
    listen_fd = server_init(server_port, poll, log); // Initiate server and start listening on specified port

    // Install signal handler for SIGINT
    sigint_flag = 0;
	struct sigaction myaction = {{0}};
    myaction.sa_handler = sigint_handler;

    if (sigaction(SIGINT, &myaction, NULL) == -1)
        printf("signal handler failed to install\n");

    int client_fd;
    struct sockaddr_in client_addr;
    socklen_t client_addr_len = sizeof(client_addr);
    // May have to modify number of bytes
    char *buffer;
    user_t *tempUser;
    petrV_header receiveHeader;
    petrV_header *sendHeader = (petrV_header *) calloc(1, sizeof(petrV_header));
    int retVal;

    pthread_t tid;

    // Loop while program has not received a SIGINT
    while (!sigint_flag) 
    {
        // Wait and Accept the connection from client
        client_fd = accept(listen_fd, (struct sockaddr *)&client_addr, &client_addr_len);
        if (client_fd == -1 && errno == EINTR)
        {
            if (sigint_flag)
            {  
                free(sendHeader);
                handle_int(listen_fd);
                fclose(logPtr);
                return;
            }   
            else
                continue;
        }

        // Read first message from client socket
        rd_msgheader(client_fd, &receiveHeader);

        // Check if message is LOGIN 
        // (all other msg_types should be handled in the client threads)
        if (receiveHeader.msg_type != LOGIN)
        {
            close(client_fd);
            continue;
        }

        // Read even if message is not LOGIN since we want to clear client_fd
        buffer = calloc(receiveHeader.msg_len, sizeof(char));
        read(client_fd, buffer, receiveHeader.msg_len);

        sem_wait(&list);
        retVal = FindInList(userList, buffer, tempUser);
        sem_post(&list);
        // User not in list
        if (retVal == 0)
        {
            sem_wait(&log_sem);
            fprintf(logPtr, "CONNECTED %s\n", buffer);
            sem_post(&log_sem);
            tempUser = (user_t *) calloc(1, sizeof(user_t));
            tempUser->username = buffer;
            tempUser->socket_fd = client_fd;
            sem_wait(&list);
            InsertAtHead(userList, tempUser);
            sem_post(&list);
            sendHeader->msg_len = 0;
            sendHeader->msg_type = OK;
            wr_msg(client_fd, sendHeader, NULL);
        }
        // User in list but not active
        else if (retVal == 1)
        {
            sem_wait(&log_sem);
            fprintf(logPtr, "RECONNECTED %s\n", buffer);
            sem_post(&log_sem);
            free(buffer);
            // Update socket_fd of user_t entry
            sem_wait(&list);
            tempUser->socket_fd = client_fd;
            sem_post(&list);
            sendHeader->msg_len = 0;
            sendHeader->msg_type = OK;
            wr_msg(client_fd, sendHeader, NULL);
        }
        // User active in list
        else
        {
            sem_wait(&log_sem);
            fprintf(logPtr, "REJECT %s\n", buffer);
            sem_post(&log_sem);
            free(buffer);
            sendHeader->msg_len = 0;
            sendHeader->msg_type = EUSRLGDIN;
            wr_msg(client_fd, sendHeader, NULL);
            // Increment clientCnt but not threadCnt
            sem_wait(&stats);
            ++curStats.clientCnt;
            sem_post(&stats);
            continue;
        }

        // Increment curStats
        sem_wait(&stats);
        ++curStats.clientCnt;
        ++curStats.threadCnt;
        sem_post(&stats);

        // Create thread for client
        pthread_create(&tid, NULL, run_client, (void *) tempUser); 
    }

    free(sendHeader);
    handle_int(listen_fd);
    fclose(logPtr);
    return;
}

void* run_client(void *user_entry)
{
    user_t *tempUser = (user_t *) user_entry;
    // Update tid of user_t entry
    sem_wait(&list);
    tempUser->tid = pthread_self();
    int client_fd = tempUser->socket_fd;
    // Initialize a local copy of pollVotes
    uint32_t locVotes = tempUser->pollVotes;
    sem_post(&list);
    int retVal;
    char *buffer;
    petrV_header receiveHeader;
    petrV_header *sendHeader = (petrV_header *) calloc(1, sizeof(petrV_header));

    while (!sigint_flag)
    {
        if (rd_msgheader(client_fd, &receiveHeader) == -1)
        {
            // Update pollVotes and socket_fd
            sem_wait(&list);
            tempUser->socket_fd = -1;
            tempUser->pollVotes = locVotes;
            sem_post(&list);
            close(client_fd);
            free(sendHeader);
            return NULL;
        }

        if (receiveHeader.msg_type == PLIST)
        {
            int index, responded = 0, length = 0, fillIndex;
            char **tempBuf = calloc(32, sizeof(char *));
            char *storageBuf;

            // Build poll list
            for (index = 0; index < 32; index++)
            {
                // Acquire semaphore to access index of pollArray
                sem_wait(&poll_sem[index]);
                if (pollArray[index].question == NULL)
                {
                    sem_post(&poll_sem[index]);
                    continue;
                }
                // Check if user responded to poll
                responded = 0;
                if (((locVotes >> index) & 0x1) == 1)
                    responded = 1;
                tempBuf[index] = build_pollLine(index, responded, &length);
                sem_post(&poll_sem[index]);
            }

            buffer = calloc(length + 1, sizeof(char));
            storageBuf = calloc(length + 1, sizeof(char));
            for (fillIndex = 0; fillIndex < 32; fillIndex++)
            {
                sem_wait(&poll_sem[fillIndex]);
                if (pollArray[fillIndex].question == NULL)
                {
                    sem_post(&poll_sem[fillIndex]);
                    continue;
                }
                sem_post(&poll_sem[fillIndex]);
                strcpy(storageBuf, buffer);
                sprintf(buffer, "%s%s", storageBuf, tempBuf[fillIndex]);
                free(tempBuf[fillIndex]);
            }

            free(tempBuf);
            free(storageBuf);

            sendHeader->msg_len = length + 1;
            sendHeader->msg_type = PLIST;
            wr_msg(client_fd, sendHeader, buffer);
            free(buffer);
            // Print PLIST to log
            sem_wait(&log_sem);
            fprintf(logPtr, "%s PLIST\n", tempUser->username);
            sem_post(&log_sem);
            continue;
        }

        if (receiveHeader.msg_type == LOGOUT)
        {
            // Update pollVotes and socket_fd
            sem_wait(&list);
            tempUser->socket_fd = -1;
            tempUser->pollVotes = locVotes;
            sem_post(&list);
            // Send OK message to user
            sendHeader->msg_len = 0;
            sendHeader->msg_type = OK;
            wr_msg(client_fd, sendHeader, NULL);
            close(client_fd);
            // Print LOGOUT to log
            sem_wait(&log_sem);
            fprintf(logPtr, "%s LOGOUT\n", tempUser->username);
            sem_post(&log_sem);
            free(sendHeader);
            return NULL;
        }

        buffer = calloc(receiveHeader.msg_len, sizeof(char));
        retVal = read(client_fd, buffer, receiveHeader.msg_len);

        if (retVal == -1 && errno == EINTR)
        {
            // Update pollVotes and socket_fd
            sem_wait(&list);
            tempUser->socket_fd = -1;
            tempUser->pollVotes = locVotes;
            sem_post(&list);
            // Send OK message to user
            sendHeader->msg_len = 0;
            sendHeader->msg_type = OK;
            wr_msg(client_fd, sendHeader, NULL);
            close(client_fd);
            // Print LOGOUT to log
            sem_wait(&log_sem);
            fprintf(logPtr, "%s LOGOUT\n", tempUser->username);
            sem_post(&log_sem);
            free(sendHeader);
            free(buffer);
            return NULL;
        }

        if (receiveHeader.msg_type == VOTE)
        {
            int pollNum, optionNum;
            sscanf(buffer, "%d %d", &pollNum, &optionNum);

            sem_wait(&poll_sem[pollNum]);
            // If poll not found
            if (pollArray[pollNum].question == NULL)
            {
                sem_post(&poll_sem[pollNum]);
                sendHeader->msg_len = 0;
                sendHeader->msg_type = EPNOTFOUND;
                wr_msg(client_fd, sendHeader, NULL);
            }
            // If choice does not exist for poll
            else if (pollArray[pollNum].options[optionNum].text == NULL)
            {
                sem_post(&poll_sem[pollNum]);
                sendHeader->msg_len = 0;
                sendHeader->msg_type = ECNOTFOUND;
                wr_msg(client_fd, sendHeader, NULL);
            }
            // Check if user already responded to poll
            else if (((locVotes >> pollNum) & 0x1) == 1)
            {
                sem_post(&poll_sem[pollNum]);
                sendHeader->msg_len = 0;
                sendHeader->msg_type = EPDENIED;
                wr_msg(client_fd, sendHeader, NULL);
            }
            // Otherwise user can respond to this poll
            else
            {
                // Update voteCnt for poll
                ++pollArray[pollNum].options[optionNum].voteCnt;
                sem_post(&poll_sem[pollNum]);
                // Update totalVotes for server
                sem_wait(&stats);
                ++curStats.totalVotes;
                sem_post(&stats);
                // Update pollVotes bit vector
                locVotes = locVotes | (0x1 << pollNum);
                // Send OK message to user
                sendHeader->msg_len = 0;
                sendHeader->msg_type = OK;
                wr_msg(client_fd, sendHeader, NULL);
                // Print VOTE to log
                sem_wait(&log_sem);
                fprintf(logPtr, "%s VOTE %d %d %u\n", tempUser->username, pollNum, optionNum, locVotes);
                sem_post(&log_sem);
            }
            free(buffer);
            continue;
        }

        if (receiveHeader.msg_type == STATS)
        {
            int pollIndex, length = 0;
            sscanf(buffer, "%d", &pollIndex);
            free(buffer);

            // User has not voted
            if (locVotes == 0)
            {
                sendHeader->msg_len = 0;
                sendHeader->msg_type = EPDENIED;
                wr_msg(client_fd, sendHeader, NULL);
                continue;
            }
            else if (pollIndex == -1)
            {
                int index, fillIndex;
                char **tempBuf = calloc(32, sizeof(char *));
                char *storageBuf;

                // Build poll list
                for (index = 0; index < 32; index++)
                {
                    // Acquire semaphore to access index of pollArray
                    sem_wait(&poll_sem[index]);
                    // Make sure poll exists and user responded to it
                    if (pollArray[index].question == NULL ||
                        ((locVotes >> index) & 0x1) != 1)
                    {
                        sem_post(&poll_sem[index]);
                        continue;
                    }
                    tempBuf[index] = get_voteCnts(index, &length);
                    sem_post(&poll_sem[index]);
                }

                buffer = calloc(length + 1, sizeof(char));
                storageBuf = calloc(length + 1, sizeof(char));
                for (fillIndex = 0; fillIndex < 32; fillIndex++)
                {
                    sem_wait(&poll_sem[fillIndex]);
                    if (pollArray[fillIndex].question == NULL ||
                        ((locVotes >> fillIndex) & 0x1) != 1)
                    {
                        sem_post(&poll_sem[fillIndex]);
                        continue;
                    }
                    sem_post(&poll_sem[fillIndex]);
                    strcpy(storageBuf, buffer);
                    sprintf(buffer, "%s%s", storageBuf, tempBuf[fillIndex]);
                    free(tempBuf[fillIndex]);
                }

                free(tempBuf);
                free(storageBuf);

                sendHeader->msg_len = length + 1;
                sendHeader->msg_type = STATS;
                wr_msg(client_fd, sendHeader, buffer);
                free(buffer);
                // Print STATS to log
                sem_wait(&log_sem);
                fprintf(logPtr, "%s STATS %u\n", tempUser->username, locVotes);
                sem_post(&log_sem);
            }
            else
            {
                sem_wait(&poll_sem[pollIndex]);
                // Poll does not exist
                if (pollArray[pollIndex].question == NULL)
                {
                    sem_post(&poll_sem[pollIndex]);
                    sendHeader->msg_len = 0;
                    sendHeader->msg_type = EPDENIED;
                    wr_msg(client_fd, sendHeader, NULL);
                    continue;
                }
                else
                {
                    buffer = get_voteCnts(pollIndex, &length);
                    sem_post(&poll_sem[pollIndex]);
                    sendHeader->msg_len = length + 1;
                    sendHeader->msg_type = STATS;
                    wr_msg(client_fd, sendHeader, buffer);
                    free(buffer);
                }
                // Print STATS to log
                sem_wait(&log_sem);
                fprintf(logPtr, "%s STATS %u\n", tempUser->username, locVotes);
                sem_post(&log_sem);
            }
        }
    }

    sem_wait(&list);
    tempUser->socket_fd = -1;
    tempUser->pollVotes = locVotes;
    sem_post(&list);
    close(client_fd);
    free(sendHeader);
    return NULL;
}
