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
#include <string>
#include <cstring>
#include <iostream>
using namespace std;

#define PORT 9999
#define ERR_EXIT(a){ perror(a); exit(1); }
#define MAX_CONN 100
#define BUFFER_SIZE 4096

bool handle_request(int client_fd);
void send_index_html(int connfd);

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
        "Content-Type: text/html\r\n"
        "Connection: close\r\n"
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