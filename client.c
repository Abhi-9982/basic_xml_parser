/**
 * @file client.c
 * @author Abhinav Kumar
 * @brief  Client file to communicate with XML parser server
 * @version 0.1
 *
 */

/* Command line params:
*   1. pipe to server (/tmp/pipe_to_server)
*   2. pipe to client (/tmp/pipe_to_client)
*/

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#define DEBUG 0

#define MAX_BUFFER_SIZE 256

/* Function declarations */
void read_pipe(char* pipename, char* read_buffer);
void write_pipe(char* pipename, char* write_buffer);
void run_user_interface(char* pipe_to_server, char* pipe_to_client);
void get_cmd_handler(char* pipe_to_server, char* pipe_to_client, char* query_buf);
void set_cmd_handler(char* pipe_to_server, char* pipe_to_client, char* query_buf, char* set_data);
void response_handler(char* response_buff);



/* Globals */
char* cmd_table[] = {"get", "set", "help", "exit"};

/* command index mapping */
enum cmd_type{
    GET,
    SET,
    HELP,
    EXIT,
    CMD_MAX
};

/* Command line params:
*   arg1: pipe to server (/tmp/pipe_to_server)
*   arg2: pipe to client (/tmp/pipe_to_client)
*/
int main(int argc, char* argv[])
{
    char *pipe_to_server, *pipe_to_client;

#if DEBUG
    for(int i=0; i< argc;i++){
        printf("argc: %d, arg %s\n", i, argv[i]);
    }
#endif

    /* IPC pipe arguments */
    pipe_to_server = argv[1];
    pipe_to_client = argv[2];
    if((!pipe_to_server) || (!pipe_to_client) ){
        printf("E: IPC arguments missing.\n");
        printf("server arg: %s, client arg: %s\n", argv[1], argv[2]);
        exit(1);
    }

    /* client user interface   */
   run_user_interface( pipe_to_server, pipe_to_client);

    return 0;
}




/**
 * @brief Read from the pipe
 *
 * @param pipename
 * @param read_buffer
 */
void read_pipe(char* pipename, char* read_buffer)
{
    int fd = open(pipename, O_RDONLY);
    read(fd, read_buffer, MAX_BUFFER_SIZE);

#if DEBUG
    printf("client read: %s\n", read_buffer);
#endif

    close(fd);
}

/**
 * @brief Write to the pipe
 *
 * @param pipename
 * @param write_buffer
 */
void write_pipe(char* pipename, char* write_buffer)
{
    int fd = open(pipename, O_WRONLY);
    write(fd, write_buffer, strlen(write_buffer) + 1);

#if DEBUG
    printf("client write: %s\n", write_buffer);
#endif

    close(fd);
}

void run_user_interface(char* pipe_to_server, char* pipe_to_client)
{
    char cmd_type_input[10];
    char cmd_query_input[MAX_BUFFER_SIZE];
    char cmd_data_input[MAX_BUFFER_SIZE];

    /* Check IPC named pipes validity */
    if ((access(pipe_to_server, F_OK) == 0) && (access(pipe_to_client, F_OK) == 0))
    {
        printf("FIFO pipes exist.\n");
    }
    else
    {
        printf("ERROR: FIFO pipes do not exist. Server might not be running. Exiting...\n");
        exit(1);
    }

    /* User interface */
    while(1)
    {
        int cmd_id = -1;

        printf("Input command type: \n");
        scanf("%s", cmd_type_input);

        /* Check command validity */
        for(int i=0; i<CMD_MAX; i++)
        {
            if((strcmp(cmd_type_input, cmd_table[i]) == 0))
            {
                cmd_id = i;
#if DEBUG
                printf("id: %d, cm id: %d\n", i, cmd_id);
#endif
            }
        }
        if(cmd_id < 0){
            printf("E: Invalid command type. Type <help> for more info.\n");
            continue;
        }

        /* Run command */
        switch(cmd_id)
        {
            case GET:
                printf("Enter xml query:\n");
                scanf("%s", cmd_query_input);

                /* handle the command */
                get_cmd_handler(pipe_to_server,pipe_to_client,cmd_query_input);
                break;
            case SET:
                printf("Enter xml query:\n");
                scanf("%s", cmd_query_input);

                printf("Enter set query data input:\n");
                /* Use fgets() as data could be space separated.
                Use getchar() to remove prev '\n' input present in stdin buffer */
                getchar();
                fgets(cmd_data_input, MAX_BUFFER_SIZE, stdin);

                /* Remove \n at the end */
                cmd_data_input[strlen(cmd_data_input) - 1] = '\0';

                /* handle the command */
                set_cmd_handler(pipe_to_server, pipe_to_client, cmd_query_input, cmd_data_input);
                break;
            case HELP:
                printf("Commands:\n");
                for(int i=0; i<CMD_MAX; i++)
                {
                    printf("\t%d.  %s\n", i+1, cmd_table[i]);
                }
                break;
            case EXIT:
                exit(0);
                break;
            default:
                printf("E: Invalid command type. Type <help> for more info.\n");
                break;
        }
    }
}


void get_cmd_handler(char* pipe_to_server, char* pipe_to_client, char* query_buf)
{
    char transmit_packet[MAX_BUFFER_SIZE], response_packet[MAX_BUFFER_SIZE];

    /* Create transmit packet with delimiter ('|')*/
    snprintf(transmit_packet, MAX_BUFFER_SIZE, "get|%s", query_buf);

#if DEBUG
    printf("transmit: %s\n", transmit_packet);
#endif

    /* Send packet to server */
    write_pipe(pipe_to_server, transmit_packet);

    /* Receive response from server */
    read_pipe(pipe_to_client,response_packet);

#if DEBUG
    printf("response: %s\n", response_packet);
#endif

    /* Process response packet */
    response_handler(response_packet);
}

void set_cmd_handler(char* pipe_to_server, char* pipe_to_client, char* query_buf, char* set_data)
{
    char transmit_packet[MAX_BUFFER_SIZE], response_packet[MAX_BUFFER_SIZE];

    /* Create transmit packet with delimiter ('|')*/
    snprintf(transmit_packet, MAX_BUFFER_SIZE, "set|%s|%s", query_buf,set_data);

#if DEBUG
    printf("transmit: %s\n", transmit_packet);
#endif

    /* Send packet to server */
    write_pipe(pipe_to_server, transmit_packet);

    /* Receive response from server */
    read_pipe(pipe_to_client,response_packet);

#if DEBUG
    printf("response: %s\n", response_packet);
#endif

    /* Process response packet */
    response_handler(response_packet);

}

void response_handler(char* response_buff)
{
    char packets[3][MAX_BUFFER_SIZE];
    int index = 0;

    /* parse the response */
    char* token = strtok(response_buff, "|");
    while (token != NULL)
    {
        strcpy(packets[index++],  token);
#if DEBUG
        printf("idx: %d, pkt: %s\n", index-1, packets[index-1]);
#endif
        token = strtok(NULL, "|");
    }

    printf("\n-----\n");

    /* Print output accordingly */
    if(strcmp(packets[0], "error") == 0)
    {
        printf("Error: %s\n", packets[1]);
    }
    else if (strcmp(packets[0], "get") == 0)
    {
        printf("Value: %s\n", packets[1]);
        printf("Data type: %s\n", packets[2]);
    }
    else if (strcmp(packets[0], "set") == 0)
    {
        printf("%s\n", packets[1]);
    }
    else
    {
        printf("Invalid cmd type response from server: %s\n", packets[0]);
    }

    printf("-----\n");

}