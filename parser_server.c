/**
 * @file parser_server.c
 * @author Abhinav Kumar
 * @brief  Server file to to parse XML
 * @version 0.1
 *
 */

/* Command line params:
*   1. path to XML file
*/

/* IPC pipes names:
*   1. pipe to server (/tmp/pipe_to_server)
*   2. pipe to client (/tmp/pipe_to_client)
*/

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <signal.h>
#include <ctype.h>


/* Macros */
#define DEBUG 0
#define MAX_BUFFER_SIZE 256
#define DOC_BUFFER_SIZE (8*1024)


/* Declarations */

/* XML Node structure */
typedef struct Node{
    char *tagname;                      // name
    char *comment;                      // comment if present
    char *content;                         // content
    struct Node **children;        //  nodes under it
    int child_count;                       // count of nodes under it
}Node;

/* Hold other special data */
typedef struct comment_st{
    char * xml_header;                                   /* XML header */
    char **comments_before_root;         /* Comments before root */
    int cnt_comm_bef_root;                       /* Comments before root count */
    char **comments_after_root;             /* Comments after root */
    int cnt_comm_aft_root;                        /* Comments after root count*/
}comment_st;

/* Globals */

/* Named pipes (FIFO) */
char * pipe_to_server = "/tmp/pipe_to_server";
char * pipe_to_client = "/tmp/pipe_to_client";
int pipe_fd;

/* Parser position */
char * parser_pos = NULL;

Node * root_node = NULL;
comment_st * g_comments = NULL;
char *document_buffer = NULL;


/* Function declarations */

void read_pipe(char* pipename, char* read_buffer);
void write_pipe(char* pipename, char* write_buffer);
void sigint_handler(int);
void trim_trailing_whitespace(char * buffer);
const char* get_data_type(const char* content);
char* extract_arr_value(const char* content, int index) ;
int update_array_value(char* content, int index, const char* new_value) ;
void process_request(char * recv_buf, char* resp_buf, char* xml_file);
void handle_query(char* q_type, char* query, char* set_value, char* response_buff, char* xml_file);
void read_xml_file(char* file_path, char* doc_buffer, Node* root, comment_st* comm_st);
int parse_xml_doc_buffer(char * xml_buf, Node* root, comment_st* comm_st);
void extract_comment(char * comment_buff);
void skip_whitespace(void);
int parse_xml_node(Node * parent);
void free_doctree(Node * parent);
void free_global_comments(comment_st* comment_node);
void print_doctree(Node *parent, int depth);
void print_global_comments(comment_st* comment_node);
void save_to_file(Node *root, comment_st *global_comments, const char *filename);
void save_global_comments(comment_st *comment_node, FILE *file);
void save_xml_tree(Node *parent, FILE *file, int depth);
void free_resources(void);



/* Command line params:
*   arg 1: path to XML file
*/
int main(int argc, char* argv[])
{
    char * xml_filepath;
    char recv_buffer[MAX_BUFFER_SIZE], resp_buffer[MAX_BUFFER_SIZE];


#if DEBUG
    for(int i=0; i< argc;i++){
        printf("argc: %d, arg %s\n", i, argv[i]);
    }
#endif

    /* XML file argument */
    xml_filepath = argv[1];
    // printf("file: %s\n", xml_filepath);
    if(!xml_filepath){
        printf("E: XML filepath missing.\n");
        exit(1);
    }

    /* Handle sigint */
    signal(SIGINT, sigint_handler);

    /*Make Pipes for IPC with read, write permissions */
    mkfifo(pipe_to_server, 0666);
    mkfifo(pipe_to_client, 0666);

    /* Init node structure*/
    root_node = (Node *)calloc(1, sizeof(Node));

    /* Init comment structure*/
    g_comments = (comment_st *)calloc(1, sizeof(comment_st));

    /* Read input file and save to buffer */
    /* Parse the buffer and save the contents in the tree DS */
    read_xml_file(xml_filepath, document_buffer, root_node, g_comments);

    /* Server
            - Read request from client
            - Handle Request (XML handler)
            - Send Response back to client
    */
   printf("\n -----------XML Parser Server Start------------\n");
    while(1)
    {


        /* Read request from client */
        read_pipe(pipe_to_server,recv_buffer);

        /* Parse and handle request */
        process_request(recv_buffer, resp_buffer, xml_filepath);

        /* Send response to client   */
        write_pipe(pipe_to_client, resp_buffer);
    }

    return 0;
}


/***********

Function Definitions

************/


/**
 * @brief handles exit gracefully
 *
 * @param s
 */
void sigint_handler(int s)
{
    printf("\nCaught signal: %d, Cleaning up.....\n", s);

    free_resources();

    exit(0);
}

/* Free all resources for grace exit */
void free_resources(void)
{
    /*Free Allocated memory */
    printf("Freeing Tree and comments\n");
    free_global_comments(g_comments);
    free_doctree(root_node);

    /* Close and remove pipes */
    printf("Freeing file resources\n");
    close(pipe_fd);
    unlink(pipe_to_server);
    unlink(pipe_to_client);

    printf("Done\n");
}


/**
 * @brief Read from the pipe
 *
 * @param pipename
 * @param read_buffer
 */
void read_pipe(char* pipename, char* read_buffer)
{
    pipe_fd= open(pipename, O_RDONLY);
    read(pipe_fd, read_buffer, MAX_BUFFER_SIZE);
#if DEBUG
    printf("server read: %s\n", read_buffer);
#endif
    close(pipe_fd);
}

/**
 * @brief Write to the pipe
 *
 * @param pipename
 * @param write_buffer
 */
void write_pipe(char* pipename, char* write_buffer)
{
    pipe_fd = open(pipename, O_WRONLY);
    write(pipe_fd, write_buffer, strlen(write_buffer) + 1);
#if DEBUG
    printf("server write: %s\n", write_buffer);
#endif
    close(pipe_fd);
}

/* Remove spaces from the end in the buffer */
void trim_trailing_whitespace(char * buffer)
{
    int end_index=0;

    if(!buffer)
    {return;}

    // calculate length
    while(buffer[end_index] != '\0')
    {
        end_index++;
    }
    end_index--; // for last non null ch

    // trim end whitespaces
    while (end_index >= 0 && isspace(buffer[end_index]))
    {
        buffer[end_index] = '\0';
        end_index--;
    }

}

/* Process Command packet from client */
void process_request(char * recv_buf, char* resp_buf, char* xml_file)
{
    char args[3][MAX_BUFFER_SIZE];
    char *delimiter = "|";

    /* Parse Command packet */
    int i=0;
    char* token = strtok(recv_buf, delimiter);
    while(token != NULL)
    {
        strcpy(args[i], token);

#if DEBUG
        printf("Token: %d, %s\n", i, args[i]);
#endif

        token = strtok(NULL, delimiter);
        i++;
    }

    /* Handle request and create response */
    handle_query(args[0], args[1], args[2], resp_buf, xml_file);

}

/* Extract value from string format array */
char* extract_arr_value(const char* content, int index)
{
    //array starts with '[' and ends with ']'
    if (content[0] != '[' || content[strlen(content) - 1] != ']')
    {
        return NULL;
    }

    // Skip the opening '['
    char* temp_content = strdup(content + 1);
    temp_content[strlen(temp_content) - 1] = '\0';  // Remove the closing ']'

    char* token = strtok(temp_content, " ");  // Split values by space
    int curr_index = 0;

    while (token != NULL)
    {
        if (curr_index == index)
        {
            char* value = strdup(token);
            free(temp_content);
            return value;
        }
        token = strtok(NULL, " ");
        curr_index++;
    }

    // Free the duplicated string
    free(temp_content);

    return NULL;  // Index out of bounds
}

/* Update the array value at provided index */
int update_array_value(char* content, int index, const char* new_value)
{
    // array starts with '[' and ends with ']'
    if (content[0] != '[' || content[strlen(content) - 1] != ']')
    {
        return -1;  // Not a valid array
    }

    // Skip the opening '['
    char* temp_content = strdup(content + 1);
    temp_content[strlen(temp_content) - 1] = '\0';  // Remove the closing ']'

    char* tokens[128];  // Temporary storage for tokens
    int token_count = 0;
    char* token = strtok(temp_content, " ");  // Split values by space

    while (token != NULL) {
        tokens[token_count++] = token;
        token = strtok(NULL, " ");
    }

    if (index >= token_count || index < 0) {
        free(temp_content);
        return -1;  // Index out of bounds
    }

    // Update the value at the specified index
    tokens[index] = strdup(new_value);

    // Reconstruct the array as a string
    char* new_content = (char *)malloc(strlen(content) + strlen(new_value) + 1);
    strcpy(new_content, "[");
    for (int i = 0; i < token_count; i++)
    {
        strcat(new_content, tokens[i]);
        if (i < token_count - 1)
        {
            strcat(new_content, " ");
        }
    }
    strcat(new_content, "]");

    // Replace the old content with the updated content
    strcpy(content, new_content);

    free(temp_content);
    free(new_content);

    return 0;  // Success
}

/* Handle the query types from client and create response packet */
void handle_query(char* q_type, char* query, char* set_value, char* response_buff, char* xml_file)
{
    char* query_tags[16];   // Max depth: 16
    int query_depth = 0, is_array_flg = 0, arr_index = -1;
    char temp_content_buf[256];

    /* Parse query */
    char * token = strtok(query, ".");
    while(token != NULL)
    {
        query_tags[query_depth++] = token;

#if DEBUG
        printf("query depth: %d : %s\n", query_depth -1, query_tags[query_depth-1]);
#endif

        // get next token
        token = strtok(NULL, ".");
    }

    // check if array query
    if(isdigit(query_tags[query_depth - 1][0]))
    {
        is_array_flg = 1;

        // get index from query
        arr_index = atoi(query_tags[query_depth - 1]);

        // exclude this from traversal
        query_depth--;
    }

    /* Find the node in the tree */

    // start with global rrot node
    Node * current_node = root_node;

    // check root node
    if(strcmp(current_node->tagname, query_tags[0]) != 0)
    {
        sprintf(response_buff, "error|Invalid tag node");
        return;
    }

    // check the rest
    for(int i=1; i< query_depth; i++)
    {
        int found_flg =0;

        // check for child match
        for (int j = 0; j < current_node->child_count; j++)
        {
            if(strcmp(current_node->children[j]->tagname, query_tags[i]) == 0)
            {
                current_node = current_node->children[j];
                found_flg = 1;
                break;
            }
        }

        if(!found_flg)
        {
            sprintf(response_buff, "error|Invalid tag node");
            return;
        }

    }

    /* Handle query types */
    if(strcmp(q_type, "get") == 0)
    {
        if(is_array_flg)
        {
            if(current_node->content != NULL && current_node->content[0] == '[' )
            {
                // handle array
                trim_trailing_whitespace(current_node->content); // remove whitespaces at end
                strcpy(temp_content_buf, current_node->content);
                char * array_val = extract_arr_value(temp_content_buf, arr_index);
                if(array_val)
                {
                    trim_trailing_whitespace(array_val);
                    const char* data_type = get_data_type(array_val);
                    sprintf(response_buff, "get|%s|%s", array_val, data_type);
                }
                else
                {
                    sprintf(response_buff, "error|index out of bounds");
                }
            }
            else{
                sprintf(response_buff, "error|Not an array");
            }
        }
        else
        {
            // regular content
            if(current_node->content)
            {
                trim_trailing_whitespace(current_node->content);
                const char* data_type = get_data_type(current_node->content);
                sprintf(response_buff, "get|%s|%s", current_node->content, data_type);
            }
            else
            {
                // empty tag
                sprintf(response_buff, "error|No content");
            }
        }
    }
    else if (strcmp(q_type, "set") == 0)
    {
        if(is_array_flg)
        {
             if(current_node->content != NULL && current_node->content[0] == '[' )
            {
                // handle array
                trim_trailing_whitespace(current_node->content); // remove whitespaces at end
                strcpy(temp_content_buf,current_node->content);
                if(update_array_value(temp_content_buf, arr_index, set_value) == 0)
                {
                    /* update content */
                    free(current_node->content);
                    current_node->content = (char *)malloc((strlen(temp_content_buf) + 1)* sizeof(char));

                    if(current_node->content == NULL)
                    {
                        // failure
                        sprintf(response_buff, "error|setting value failure");

                    }
                    else
                    {
                        // copy to string
                        strcpy(current_node->content, temp_content_buf);

                        /* save xml to file */
                        save_to_file(root_node,g_comments, xml_file);

                        sprintf(response_buff, "set|success");
                    }
                }
                else
                {
                    sprintf(response_buff, "error|index out of bounds");
                }
            }
            else{
                sprintf(response_buff, "error|Not an array");
            }
        }
        else
        {
            // regular content
            free(current_node->content);
            current_node->content = strdup(set_value);

            /* save xml to file */
            save_to_file(root_node,g_comments, xml_file);

            sprintf(response_buff, "set|success");
        }
    }
    else{
        sprintf(response_buff, "error|Invalid query type");
        return;
    }

}

/* Get the data type */
const char* get_data_type(const char* content)
{
    int is_int = 1,  is_float = 0;
    int len = strlen(content);

    for (int i = 0; i < len ; i++)
    {
        if (content[i] == '.')
        {
            if (is_int)
            {
                is_float = 1;
                is_int = 0;
            }
            else
            {
                // More than one dot, invalid number
                return "string";
            }
        }
        else if (!isdigit(content[i]) || isspace(content[i]))
        {
            return "string";  // Any non-numeric character
        }
    }

    if (is_int)
    {
        return "int";
    }
     else if (is_float)
    {
        return "float";
    }

    return "string";
}

/* Read the XML file provided */
void read_xml_file(char* file_path, char* doc_buffer, Node* root, comment_st* comm_st)
{
    int ch;
    size_t idx = 0;
    size_t buffer_size = DOC_BUFFER_SIZE;
    // char* doc_buffer=NULL; // might do local only

    /* Read file to buffer */
    /* Open file */
    FILE * file = fopen(file_path, "r");
    if(!file)
    {
        printf("Error: Failed to open file: %s\n", file_path);
        exit(1);
    }

    /* Allocate memory for buffer */
    doc_buffer = (char *)malloc(buffer_size);
    if(!doc_buffer)
    {
        printf("Error: Failed to allocate buffer\n");
        exit(1);
    }

    /* read to buffer */
    while((ch = getc(file)) != EOF)
    {
        if(idx >= buffer_size -1)
        {
            /* Reallocate buffer if size exceeds */
            buffer_size *= 2;
            char * new_buf = (char *)realloc(doc_buffer, buffer_size);
            if(!new_buf)
            {
                printf("Error: Failed to reallocate buffer\n");
                free(doc_buffer);
                fclose(file);
                exit(1);
            }
            doc_buffer = new_buf;
        }

        // Add to buffer
        doc_buffer[idx++] = (char)ch;
    }
    // Terminate buffer
    doc_buffer[idx] = '\0';

    /* Close the file */
    fclose(file);

#if DEBUG
    printf("\nRead file: %s\n", doc_buffer);
#endif

    /* Parse the buffer */
    if(parse_xml_doc_buffer(doc_buffer, root, comm_st) !=0)
    {
        printf("Error: Failed to parse file  buffer\n");
        free(doc_buffer);
        free_resources();
        exit(1);
    }

    /* Free the buffer after parsing */
    free(doc_buffer);
}

/* Parse the xml file buffer into a tree */
int parse_xml_doc_buffer(char * xml_buf, Node* root, comment_st* comm_st)
{
    char  header_buff[128], comm_buf[256];
    int header_flag =0, hdr_idx = 0;

    if(!xml_buf){
        printf("XML Buffer is empty.\n ");
        return 1;
    }

    /* Set parser position */
    parser_pos = xml_buf;

    /* Add header and comments before root */

    // Parse Header
    skip_whitespace();
    while(*parser_pos != '\0')
    {
        if(strncmp(parser_pos, "<?", 2) == 0)
        {
            parser_pos +=2;
            header_flag =1;
            while(strncmp(parser_pos, "?>", 2) != 0 && (*parser_pos != '\0'))
            {
                header_buff[hdr_idx++] = *parser_pos;
                parser_pos++;
            }
            if((strncmp(parser_pos, "?>", 2) == 0))
            {
                header_buff[hdr_idx] = '\0';
                parser_pos +=2;
                break;
            }
            else if((*parser_pos != '\0'))
            {
                // tag not closed, bad file
                printf("Error: XML file is not valid.\n");
                return 2;
            }
        }
        else
        {
            break;
        }
    }
    /* Add header to struct */
    if(header_flag)
    {
        int h_len = strlen(header_buff);
        comm_st->xml_header = (char *)malloc((h_len + 1)*sizeof(char));
        if (comm_st->xml_header == NULL) {
            printf("Error: Memory allocation failed.\n");
            return 4;
        }
        strcpy(comm_st->xml_header, header_buff);

#if DEBUG
        printf("Parsed xml header val: %s\n", comm_st->xml_header);
#endif
    }

    // Parse comments before root
    skip_whitespace();
    while(*parser_pos != '\0')
    {
        if(strncmp(parser_pos, "<!--",4) == 0)
        {
            // found comment so extract
            extract_comment(comm_buf);

            int c_len = strlen(comm_buf);

            // Add the comment to struct
            if(comm_st->cnt_comm_bef_root == 0)
            {
                // Allocate memory
                comm_st->comments_before_root = (char **)malloc(sizeof(char *));
                if (comm_st->comments_before_root == NULL)
                {
                    printf("Error: Memory allocation failed.\n");
                    return 4;
                }
            }
            else
            {
                //  reallocate memory
                char **newbuf = (char **)realloc(comm_st->comments_before_root,
                                            (comm_st->cnt_comm_bef_root + 1) * sizeof(char *));
                if (newbuf == NULL)
                {
                    printf("Error: Reallocation failed.\n");
                    return 4;
                }
                comm_st->comments_before_root = newbuf;
            }

            comm_st->comments_before_root[comm_st->cnt_comm_bef_root] = (char *)malloc((c_len + 1) * sizeof(char));
            if (comm_st->comments_before_root[comm_st->cnt_comm_bef_root] == NULL)
            {
                printf("Error: Memory allocation failed for comment.\n");
                return 4;
            }

            // Add comment
            strcpy(comm_st->comments_before_root[comm_st->cnt_comm_bef_root], comm_buf);

            // Increment comment count
            comm_st->cnt_comm_bef_root += 1;

            // for next comment
            skip_whitespace();
        }
        else if (*parser_pos == '<') {
            // encountered an opening tag
            break;
        }
        else
        {
            /* Find next comment */
            skip_whitespace();
        }
    }


    /* Create the tree struct */
    if(parse_xml_node(root) !=0 )
    {
        printf("Error parsing xml tree\n");
        return 5;
    }


    /* Add comments after root */

    // Parse comments before root
    skip_whitespace();
    while(*parser_pos != '\0')
    {
        if(strncmp(parser_pos, "<!--",4) == 0)
        {
            // found comment so extract
            extract_comment(comm_buf);

            int c_len = strlen(comm_buf);

            // Add the comment to struct
            if(comm_st->cnt_comm_aft_root == 0)
            {
                // Allocate memory
                comm_st->comments_after_root = (char **)malloc(sizeof(char *));
                if (comm_st->comments_after_root == NULL)
                {
                    printf("Error: Memory allocation failed.\n");
                    return 4;  // Error code for memory allocation failure
                }
            }
            else
            {
                //  reallocate memory
                char **newbuf = (char **)realloc(comm_st->comments_after_root,
                                            (comm_st->cnt_comm_aft_root + 1) * sizeof(char *));
                if (newbuf == NULL)
                {
                    printf("Error: Reallocation failed.\n");
                    return 4;  // Error code for memory allocation failure
                }
                comm_st->comments_after_root = newbuf;
            }

            comm_st->comments_after_root[comm_st->cnt_comm_aft_root] = (char *)malloc((c_len + 1) * sizeof(char));
            if (comm_st->comments_after_root[comm_st->cnt_comm_aft_root] == NULL)
            {
                printf("Error: Memory allocation failed for comment.\n");
                return 4;
            }

            // Add comment
            strcpy(comm_st->comments_after_root[comm_st->cnt_comm_aft_root], comm_buf);

            // Increment comment count
            comm_st->cnt_comm_aft_root += 1;

            // for next comment
            skip_whitespace();
        }
        else
        {
            /* Find next comment */
            skip_whitespace();
        }
    } // while end add comments after root

#if DEBUG
    print_global_comments(comm_st);
    print_doctree(root, 0);
#endif

    return 0;
}

/* extract the comment in file buffer, skip if buffer is NULL*/
void extract_comment(char * comment_buff)
{
    if(strncmp(parser_pos, "<!--",4) == 0)
    {
        parser_pos += 4;
        while((strncmp(parser_pos, "-->",3) != 0) && (*parser_pos != '\0'))
        {
            if (comment_buff != NULL)
            {
                // Store the comment if buffer is provided
                *comment_buff++ = *parser_pos;
            }
            parser_pos++;

        }
        if (comment_buff != NULL)
        {
            *comment_buff = '\0';
        }

        if((strncmp(parser_pos, "-->",3) == 0)){
            parser_pos +=3;
        }
    }
}

/* Skip whitespace in file buffer */
void skip_whitespace(void)
{
    while((*parser_pos == ' ') || (*parser_pos == '\n') || (*parser_pos == '\t'))
    {
        parser_pos++;
    }
}

/* Parse the file buffer to create xml tag tree */
int parse_xml_node(Node * parent)
{
    skip_whitespace();

    // Parse tag opening
    if( (*parser_pos == '<') && (*(parser_pos + 1) != '/') )
    {
        parser_pos++;

        char tag_n[128];
        int tag_idx=0;

        // get tag name
        while( *parser_pos != '>' && *parser_pos != ' ' && *parser_pos != '\0')
        {
            tag_n[tag_idx++] = *parser_pos++;
        }
        tag_n[tag_idx] = '\0';
        skip_whitespace();

        /* Allocate memory for tagname */
        parent->tagname = (char *)malloc((strlen(tag_n) + 1)* sizeof(char));
        if(parent->tagname == NULL)
        {
            printf("Error allocating memory");
            return 4;
        }

        // assign tagname
        strcpy(parent->tagname, tag_n);

#if DEBUG
        printf("Parsed tag: %s\n", parent->tagname);
#endif

        // Close tag
        if(*parser_pos == '>')
        {
            *parser_pos++; //skip over
        }

        // skip whitespaces
        skip_whitespace();

        /* Check for comment */
        if(strncmp(parser_pos, "<!--", 4) == 0)
        {
            /* Extract and add to node if first comment (Assumed: Max one comment stored at the same level) */
            if(parent->comment == NULL)
            {
                char comm_buf[256];
                extract_comment(comm_buf);

                // Allocate memory
                parent->comment = (char *)malloc((strlen(comm_buf) + 1) * sizeof(char));
                if(parent->comment == NULL)
                {
                    printf("Error allocating memory");
                    return 4;
                }
                strcpy(parent->comment, comm_buf);
#if DEBUG
                printf("Parsed comment for tag: %s\n", parent->comment); // Debug
#endif
            }
            else{
                // skip rest of the comments
                extract_comment(NULL);
            }

            skip_whitespace();
        }

        /* Check for content */
        if(*parser_pos != '<')
        {
            char content_buf[256];
            int content_idx = 0;

            // Parse content
            while (*parser_pos != '<' && *parser_pos != '\0')
            {
                content_buf[content_idx++] = *parser_pos++;
            }
            content_buf[content_idx] = '\0';

            // Allocate memory for content
            parent->content = (char *)malloc((strlen(content_buf) + 1) * sizeof(char));
            if(parent->content == NULL)
            {
                printf("Error allocating memory");
                return 4;
            }

            strcpy(parent->content, content_buf);

            skip_whitespace();
#if DEBUG
            printf("Parsed content: %s\n", parent->content); // Debug
#endif
        }

        /* Parse child nodes */
        while( *parser_pos == '<' && *(parser_pos + 1) != '/')
        {
            if(strncmp(parser_pos, "<!--", 4) == 0)
            {
                /* Is a comment: Skip */
                extract_comment(NULL);
                skip_whitespace();
            }
            else
            {
                /* Is a child: Add*/
                parent->child_count++;
                parent->children = (Node **)realloc(parent->children, (parent->child_count) * sizeof(Node *));
                parent->children[parent->child_count - 1] = (Node *)calloc(1 , sizeof(Node));

                /* Parse recurcively */
                parse_xml_node(parent->children[parent->child_count - 1]);

                skip_whitespace();
            }

        }

        // Skip closing tag
        if (*parser_pos == '<' && *(parser_pos + 1) == '/')
        {
            while (*parser_pos != '>')
            {
                parser_pos++; // skip closing tag content
            }
            parser_pos++;  // Skip '>'
        }

        return 0;

    }

    return 1;
}

/* Free the xml tag tree in memory */
void free_doctree(Node * parent)
{
    if(!parent)
    {
        return;
    }

    free(parent->tagname);
    free(parent->comment);
    free(parent->content);

    for(int i =0; i< parent->child_count; i++)
    {
        free_doctree(parent->children[i]);
    }

    free(parent->children);

    free(parent);
}

/* Free the global xml file comments saved in memory */
void free_global_comments(comment_st* comment_node)
{
    if(!comment_node)
    {
        return;
    }
    /* Free header */
    free(comment_node->xml_header);

    /* Free comments before root */
    for(int i=0; i< comment_node->cnt_comm_bef_root; i++){
        free(comment_node->comments_before_root[i]);
    }
    free(comment_node->comments_before_root);

    /* Free comments before root */
    for(int i=0; i< comment_node->cnt_comm_aft_root; i++){
        free(comment_node->comments_after_root[i]);
    }
    free(comment_node->comments_after_root);

}


#if DEBUG

/* Debug : print the parsed xml tree */
void print_doctree(Node *parent, int depth)
{
    if(!parent)
    {
        return;
    }

    for (int i = 0; i < depth; i++)
    {
        printf("  "); // indent
    }

    printf("## ");
    printf("Tname: %s ; ", parent->tagname);
    if(parent->comment)
    {
        printf("Comment: %s ; ", parent->comment);
    }
    if(parent->content)
    {
        printf("Content:%s", parent->content);
    }
    printf("##\n");

    for (int i = 0; i < parent->child_count; i++)
    {
        print_doctree(parent->children[i], depth + 1);
    }

}

/* Debug : print the parsed xml global comments */
void print_global_comments(comment_st* comment_node)
{
    if(!comment_node)
    {
        return;
    }

    printf("\n\n------- Printing Global Header and Comments --------------\n\n");

    if(comment_node->xml_header)
    {
        printf("Header:  %s\n", comment_node->xml_header);
    }

    if(comment_node->comments_before_root)
    {
        for(int i=0; i< comment_node->cnt_comm_bef_root; i++){
            printf("Before Comm %d:  %s\n", i+1, comment_node->comments_before_root[i]);
        }
    }

    if(comment_node->comments_after_root)
    {
        for(int i=0; i< comment_node->cnt_comm_aft_root; i++){
            printf("After Comm %d:  %s\n", i+1, comment_node->comments_after_root[i]);
        }
    }

    printf("\n\n------- End Comments --------------\n\n");
}

#endif // ******   DEBUG

/* Save the xml tree to file */
void save_xml_tree(Node *parent, FILE *file, int depth)
{
    if (!parent)
    {
        return;
    }

    // Add indentation based on depth
    for (int i = 0; i < depth; i++)
    {
        fprintf(file, "  ");
    }

    // Print opening tag
    fprintf(file, "<%s>", parent->tagname);

    // Print comment if present
    if (parent->comment)
    {
        fprintf(file, " <!-- %s -->", parent->comment);
    }

    // Print content if present
    if (parent->content)
    {
        fprintf(file, "%s", parent->content);
    }

    // Print children if present
    if (parent->child_count > 0)
    {
        fprintf(file, "\n");
        for (int i = 0; i < parent->child_count; i++)
        {
            save_xml_tree(parent->children[i], file, depth + 1);
        }

        // Add indentation again for the closing tag
        for (int i = 0; i < depth; i++)
        {
            fprintf(file, "  ");
        }
    }

    // Print closing tag
    fprintf(file, "</%s>\n", parent->tagname);
}

/* save the comments to the xml file */
void save_global_comments(comment_st *comment_node, FILE *file)
{
    if (!comment_node)
    {
        return;
    }

    // Save XML header if present
    if (comment_node->xml_header)
    {
        fprintf(file, "<?%s?>\n", comment_node->xml_header);
    }

    /* Write comments before root if present */
    if(comment_node->cnt_comm_bef_root)
    {
        for (int i = 0; i < comment_node->cnt_comm_bef_root; i++)
    {
        fprintf(file, "<!-- %s -->\n", comment_node->comments_before_root[i]);
    }
    }

}

/* Wrapper to save the whole xml file */
void save_to_file(Node *root, comment_st *global_comments, const char *filename)
{
    FILE *file = fopen(filename, "w");
    if (!file)
    {
        printf("Error: Error opening file for writing.\n");
        return;
    }

    // Write global comments and XML header
    save_global_comments(global_comments, file);

    // Write XML tree
    save_xml_tree(root, file, 0);

    // Write comments after the root element
    if (global_comments->comments_after_root)
    {
        for (int i = 0; i < global_comments->cnt_comm_aft_root; i++)
        {
            fprintf(file, "<!-- %s -->\n", global_comments->comments_after_root[i]);
        }
    }

    fclose(file);

    printf("XML file saved to %s successfully.\n", filename);
}