#include<stdio.h>
#include<stdbool.h>
#include<stdlib.h>
#include<string.h>
#include<sys/socket.h>
#include<arpa/inet.h>
#include<sys/ioctl.h>
#include<net/if.h>
#include<unistd.h>
#include <poll.h>
#include <stdint.h>
#include <string>
#include <cstring>
#include <iostream>
using namespace std;

#define PORT 9999
#define ERR_EXIT(a){ perror(a); exit(1); }
#define MAX_CONN 100
#define BUFFER_SIZE 4096

static char encoding_table[] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
                                'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
                                'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
                                'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
                                'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
                                'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
                                'w', 'x', 'y', 'z', '0', '1', '2', '3',
                                '4', '5', '6', '7', '8', '9', '+', '/'};
static char *decoding_table = NULL;
static int mod_table[] = {0, 2, 1};
char *base64_encode(const unsigned char *data, size_t input_length, size_t *output_length);
unsigned char *base64_decode(const char *data, size_t input_length, size_t *output_length);
void build_decoding_table();
void base64_cleanup();

bool handle_request(int client_fd);
void send_index_html(int connfd);
void send_401(int client_fd);

int main(int argc, char *argv[]){
    if(argc != 2){
        fprintf(stderr, "Usage: ./ server [port]\r\n");
        return -1;
    }
    int port = atoi(argv[1]);

    int listenfd, connfd;
    struct sockaddr_in server_addr, client_addr;
    int client_addr_len = sizeof(client_addr);

    // Get socket file descriptor
    if((listenfd = socket(AF_INET , SOCK_STREAM , 0)) < 0){
        ERR_EXIT("socket()");
    }

    // Set server address information
    bzero(&server_addr, sizeof(server_addr)); // erase the data
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    server_addr.sin_port = htons(port);

    // Bind the server file descriptor to the server address
    if(bind(listenfd, (struct sockaddr *)&server_addr , sizeof(server_addr)) < 0){
        ERR_EXIT("bind()");
    }

    // Listen on the server file descriptor
    if(listen(listenfd , 3) < 0){
        ERR_EXIT("listen()");
    }

    struct pollfd fds[MAX_CONN + 1];
    fds[0].fd = listenfd;
    fds[0].events = POLLIN;
    for (int i = 1; i <= MAX_CONN; i++) {
        fds[i].fd = -1;
    }
    int activity;
    while(1){
        activity =  poll(fds, MAX_CONN + 1, -1);
        if (activity < 0) {
            ERR_EXIT("poll()");
        }

        if (fds[0].revents & POLLIN){
            // Accept the client and get client file descriptor
            if((connfd = accept(listenfd, (struct sockaddr *)&client_addr, (socklen_t*)&client_addr_len)) < 0){
                ERR_EXIT("accept()");
            }
            send_index_html(connfd);
            for (int i = 1; i <= MAX_CONN; i++) {
                if (fds[i].fd == -1) {
                    fds[i].fd = connfd;
                    fds[i].events = POLLIN;
                    break;
                }
            }
        }

        for(int i = 1; i <= MAX_CONN; i++){
            if (fds[i].revents & POLLIN) {
                bool ifclosed = handle_request(fds[i].fd);
                if (ifclosed){
                    close(fds[i].fd);
                    fds[i].fd = -1;
                }
            }
        }
    }
    close(listenfd);
}

bool handle_request(int client_fd){
    char buffer[BUFFER_SIZE];
    memset(buffer, 0, BUFFER_SIZE);
    read(client_fd, buffer, BUFFER_SIZE);
    string request(buffer);
    size_t connection_pos = request.find("Connection:");
    if (connection_pos != string::npos) {
        string connection_value = request.substr(connection_pos + 11);
        cout << request << "\r\n";
        if (connection_value.find("Close") != string::npos){
            return true;
        }
    }
    return false;
}

void send_index_html(int connfd){
    FILE *file = fopen("web/index.html", "r");
    char file_buffer[BUFFER_SIZE];
    memset(file_buffer, 0, BUFFER_SIZE);
    size_t bytes_read = fread(file_buffer, sizeof(char), BUFFER_SIZE, file);
    fclose(file);

    const char *response_header =
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: text/html\r\n"
        "Content-Length: %zu\r\n"
        "\r\n";
    char header_buffer[BUFFER_SIZE];
    snprintf(header_buffer, sizeof(header_buffer), response_header, bytes_read);

    if(send(connfd, header_buffer, strlen(header_buffer), 0) < 0){
        ERR_EXIT("send()");
    }
    if(send(connfd, file_buffer, strlen(file_buffer), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_401(int client_fd){
    const char *response_401 =
    "HTTP/1.1 401 Unauthorized\r\n"
    "Server: CN2024Server/1.0\r\n"
    "WWW-Authenticate: Basic realm=\"B11902158\"\r\n"
    "Content-Type: text/plain\r\n"
    "Content-Length: 13\r\n"
    "\r\n"
    "Unauthorized\r\n";
    if(send(client_fd, response_401, strlen(response_401), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_404(int client_fd){
    const char *response_404 =
    "HTTP/1.1 404 Not Found\r\n"
    "Server: CN2024Server/1.0\r\n"
    "Content-Type: text/plain\r\n"
    "Content-Length: 10\r\n"
    "\r\n"
    "Not Found\n";
    if(send(client_fd, response_404, strlen(response_404), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

char *base64_encode(const unsigned char *data,
                    size_t input_length,
                    size_t *output_length) {
    *output_length = 4 * ((input_length + 2) / 3);
    char *encoded_data = (char *)malloc(*output_length);
    if (encoded_data == NULL) return NULL;
    for (int i = 0, j = 0; i < input_length;) {
        uint32_t octet_a = i < input_length ? (unsigned char)data[i++] : 0;
        uint32_t octet_b = i < input_length ? (unsigned char)data[i++] : 0;
        uint32_t octet_c = i < input_length ? (unsigned char)data[i++] : 0;
        uint32_t triple = (octet_a << 0x10) + (octet_b << 0x08) + octet_c;
        encoded_data[j++] = encoding_table[(triple >> 3 * 6) & 0x3F];
        encoded_data[j++] = encoding_table[(triple >> 2 * 6) & 0x3F];
        encoded_data[j++] = encoding_table[(triple >> 1 * 6) & 0x3F];
        encoded_data[j++] = encoding_table[(triple >> 0 * 6) & 0x3F];
    }
    for (int i = 0; i < mod_table[input_length % 3]; i++)
        encoded_data[*output_length - 1 - i] = '=';
    return encoded_data;
}
unsigned char *base64_decode(const char *data,
                             size_t input_length,
                             size_t *output_length) {
    if (decoding_table == NULL) build_decoding_table();
    if (input_length % 4 != 0) return NULL;
    *output_length = input_length / 4 * 3;
    if (data[input_length - 1] == '=') (*output_length)--;
    if (data[input_length - 2] == '=') (*output_length)--;
    unsigned char *decoded_data = (unsigned char *)malloc(*output_length);
    if (decoded_data == NULL) return NULL;
    for (int i = 0, j = 0; i < input_length;) {
        uint32_t sextet_a = data[i] == '=' ? 0 & i++ : decoding_table[data[i++]];
        uint32_t sextet_b = data[i] == '=' ? 0 & i++ : decoding_table[data[i++]];
        uint32_t sextet_c = data[i] == '=' ? 0 & i++ : decoding_table[data[i++]];
        uint32_t sextet_d = data[i] == '=' ? 0 & i++ : decoding_table[data[i++]];
        uint32_t triple = (sextet_a << 3 * 6)
        + (sextet_b << 2 * 6)
        + (sextet_c << 1 * 6)
        + (sextet_d << 0 * 6);
        if (j < *output_length) decoded_data[j++] = (triple >> 2 * 8) & 0xFF;
        if (j < *output_length) decoded_data[j++] = (triple >> 1 * 8) & 0xFF;
        if (j < *output_length) decoded_data[j++] = (triple >> 0 * 8) & 0xFF;
    }
    return decoded_data;
}
void build_decoding_table() {
    decoding_table = (char *)malloc(256);
    for (int i = 0; i < 64; i++)
        decoding_table[(unsigned char) encoding_table[i]] = i;
}
void base64_cleanup() {
    free(decoding_table);
}