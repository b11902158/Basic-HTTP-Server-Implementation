#include<stdio.h>
#include<stdlib.h>
#include<string.h>
#include<sys/socket.h> 
#include<arpa/inet.h>
#include<sys/ioctl.h>
#include<net/if.h>
#include<unistd.h>
#include <netdb.h>
#include <iostream>
using namespace std;

#define BUFFER_SIZE 210000000
#define PORT 9999
#define ERR_EXIT(a){ perror(a); exit(1); }

static char encoding_table[] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
                                'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
                                'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
                                'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
                                'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
                                'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
                                'w', 'x', 'y', 'z', '0', '1', '2', '3',
                                '4', '5', '6', '7', '8', '9', '+', '/'};
static int mod_table[] = {0, 2, 1};
char *base64_encode(const unsigned char *data, size_t input_length, size_t *output_length);

char buffer[BUFFER_SIZE];

int main(int argc , char *argv[]){
    if(argc != 3 && argc != 4){
        fprintf(stderr, "Usage: ./client [host] [port] [username:password]\n");
        return -1;
    }
    if(argc == 3){
        fprintf(stderr, "Invalid user or wrong password.\n");
        return -1;
    }
    int sockfd;
    struct sockaddr_in addr;
    int port = atoi(argv[2]);
    hostent *host = gethostbyname(argv[1]);
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, host->h_addr, ip, sizeof(ip));
    if((sockfd = socket(AF_INET, SOCK_STREAM, 0)) < 0){
        ERR_EXIT("socket()");
    }
    bzero(&addr,sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = inet_addr(ip);
    addr.sin_port = htons(port);
    if(connect(sockfd, (struct sockaddr*)&addr, sizeof(addr)) < 0){
        ERR_EXIT("connect()");
    }
    size_t output_length;
    char *encode = base64_encode((unsigned char*)argv[3], strlen(argv[3]), &output_length);
    string user_and_passwd(encode, output_length);
    string autho_request = 
        "GET /upload/file HTTP/1.1\r\n"
        "Host: " + string(argv[1]) + ":" + string(argv[2]) + "\r\n"
        "User-Agent: CN2024Client/1.0\r\n"
        "Connection: keep-alive\r\n"
        "Authorization: Basic " + user_and_passwd + "\r\n"
        "\r\n";
    if(send(sockfd, autho_request.c_str(), autho_request.length(), 0) < 0){
        ERR_EXIT("send()");
    }
    if((read(sockfd, buffer, BUFFER_SIZE)) < 0){
        ERR_EXIT("read()");
    }
    string autho_response(buffer);
    size_t end_of_line = autho_response.find("\r\n");
    string status = autho_response.substr(0, end_of_line);
    if (autho_response.find("401") != string::npos){
        fprintf(stderr, "Invalid user or wrong password.\n");
        close(sockfd);
        return -1;
    }
    string request = 
        "GET / HTTP/1.1\r\n"
        "Host: " + string(argv[1]) + ":" + string(argv[2]) + "\r\n"
        "User-Agent: CN2024Client/1.0\r\n"
        "Connection: keep-alive\r\n"
        "Authorization: Basic " + user_and_passwd + "\r\n"
        "\r\n";
    if(send(sockfd, request.c_str(), request.length(), 0) < 0){
        ERR_EXIT("send()");
    }
    read(sockfd, buffer, BUFFER_SIZE);
    string response(buffer);
    cout << response;
    close(sockfd);
    return 0;
}

char *base64_encode(const unsigned char *data,
                    size_t input_length,
                    size_t *output_length) {
    *output_length = 4 * ((input_length + 2) / 3);
    char *encoded_data = (char *)malloc(*output_length);
    if (encoded_data == NULL) return NULL;
    for (size_t i = 0, j = 0; i < input_length;) {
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