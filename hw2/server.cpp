#include<stdio.h>
#include<stdbool.h>
#include<stdlib.h>
#include<string.h>
#include<sys/socket.h>
#include<arpa/inet.h>
#include<sys/ioctl.h>
#include<net/if.h>
#include<unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <poll.h>
#include <stdint.h>
#include <dirent.h>
#include <vector>
#include <string>
#include <cstring>
#include <map>
#include <iostream>
using namespace std;

#define ERR_EXIT(a){ perror(a); exit(1); }
#define MAX_CONN 500
#define BUFFER_SIZE 4096

struct Req {
    bool isclosed;
    bool authorized;
};

static char encoding_table[] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
                                'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
                                'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
                                'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
                                'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
                                'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
                                'w', 'x', 'y', 'z', '0', '1', '2', '3',
                                '4', '5', '6', '7', '8', '9', '+', '/'};
static char *decoding_table = NULL;
unsigned char *base64_decode(const char *data, size_t input_length, size_t *output_length);
void build_decoding_table();
void base64_cleanup();

Req handle_request(int client_fd, char *buffer, bool isAuthenticated);
void send_something(char* buffer, int connfd, bool isAuthenticated);
void send_html(int connfd, FILE *file);
void send_list_html(int connfd, bool isfile);
void send_401(int client_fd);
void send_404(int client_fd);
void send_405_get(int client_fd);
void send_405_post(int client_fd);

int main(int argc, char *argv[]){
    if(argc != 2){
        fprintf(stderr, "Usage: ./ server [port]\r\n");
        return -1;
    }

    vector<string> dirs_to_create = {"web/files", "web/videos", "web/tmp"};
    struct stat info;
    for(const auto& dir_name : dirs_to_create){
        if(stat(dir_name.c_str(), &info) == -1)
            mkdir(dir_name.c_str(), 0755);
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
    map<int, bool> isAuthenticated;
    for(int i = 1; i <= MAX_CONN; i++){
        fds[i].fd = -1;
    }
    int activity;
    char buffer[BUFFER_SIZE];
    while(1){
        activity = poll(fds, MAX_CONN + 1, -1);
        if(activity < 0){
            ERR_EXIT("poll()");
        }
        if(fds[0].revents & POLLIN){
            // Accept the client and get client file descriptor
            if((connfd = accept(listenfd, (struct sockaddr *)&client_addr, (socklen_t*)&client_addr_len)) < 0){
                ERR_EXIT("accept()");
            }
            for(int i = 1; i <= MAX_CONN; i++){
                if(fds[i].fd == -1){
                    fds[i].fd = connfd;
                    fds[i].events = POLLIN;
                    isAuthenticated[connfd] = false;
                    break;
                }
            }
        }
        for(int i = 1; i <= MAX_CONN; i++){
            if(fds[i].revents & POLLIN){
                memset(buffer, 0, BUFFER_SIZE);
                size_t readsize = read(fds[i].fd, buffer, BUFFER_SIZE);
                cout << "client_fd: " << fds[i].fd  << " readsize: " << readsize << endl;
                if(readsize == 0){
                    close(fds[i].fd);
                    fds[i].fd = -1;
                }
                else{
                    Req request = handle_request(fds[i].fd, buffer, isAuthenticated[fds[i].fd]);
                    if(request.isclosed){
                        close(fds[i].fd);
                        fds[i].fd = -1;
                    }
                    if(request.authorized)
                        isAuthenticated[fds[i].fd] = true;
                }          
            }
        }
    }
    close(listenfd);
}

bool connection_is_close(char *buffer){
    string request(buffer);
    string conn = "Connection: ";
    size_t conn_pos = request.find(conn);
    if(conn_pos != string::npos){
        size_t startPos = conn_pos + conn.length();
        size_t endPos = request.find("\r\n", startPos);
        string conn_value = request.substr(startPos, endPos - startPos);
        if (strcasecmp("close", conn_value.c_str()) == 0){
            return true;
        }
    }
    return false;
}

bool check_authorize(char *buffer, int client_fd){
    string request(buffer);
    string authHeader = "Authorization: Basic ";
    size_t authorization_pos = request.find(authHeader);
    if(authorization_pos != string::npos){
        size_t startPos = authorization_pos + authHeader.length();
        size_t endPos = request.find("\r\n", startPos);
        string base64code = request.substr(startPos, endPos - startPos);
        size_t output_length;
        unsigned char *decoded = base64_decode(base64code.c_str(), base64code.length(), &output_length);
        string user_and_passwd(reinterpret_cast<char*>(decoded), output_length);
        free(decoded);
        FILE *file = fopen("secret", "r");
        char file_buffer[BUFFER_SIZE];
        memset(file_buffer, 0, BUFFER_SIZE);
        if(file != NULL)
            fread(file_buffer, sizeof(char), BUFFER_SIZE, file);
        fclose(file);
        string credentials(file_buffer);
        size_t pos = credentials.find(user_and_passwd);// 114:5 can be authorized, wrong
        if(pos != string::npos)
            return true;
        else
            return false;
    }
    return false;
}

Req handle_request(int client_fd, char *buffer, bool isAuthenticated){
    const char* headerEnd = strstr(buffer, "\r\n\r\n");
    size_t headerLength = headerEnd - buffer + 4;
    char* headers = new char[headerLength + 1];
    strncpy(headers, buffer, headerLength);
    headers[headerLength] = '\0';
    Req requestbool;
    requestbool.isclosed = connection_is_close(headers);
    requestbool.authorized = check_authorize(headers, client_fd);
    isAuthenticated |= requestbool.authorized;
    send_something(headers, client_fd, isAuthenticated);
    return requestbool;
}

void send_something(char* buffer, int connfd, bool isAuthenticated){
    string request(buffer);
    size_t method_len = request.find(" ");
    string method = request.substr(0, method_len);
    size_t endPos = request.find(" ", method_len+1);
    string route = request.substr(method_len+1, endPos - method_len - 1);
    if(route == "/"){
        if(method == "GET"){
            FILE *file = fopen("web/index.html", "r");
            send_html(connfd, file);
        }
        else
            send_405_get(connfd);
    }
    else if(route == "/upload/file"){
        if(method != "GET")
            send_405_get(connfd);
        else{
            if(isAuthenticated == false)
                send_401(connfd);
            else{
                FILE *file = fopen("web/uploadf.html", "r");
                send_html(connfd, file);
            }
        }
    }
    else if(route == "/upload/video"){
        if(method != "GET")
            send_405_get(connfd);
        else{
            if(isAuthenticated == false)
                send_401(connfd);
            else{
                FILE *file = fopen("web/uploadv.html", "r");
                send_html(connfd, file);
            }
        }
    }
    else if(route == "/file/"){
        if(method != "GET")
            send_405_get(connfd);
        else
            send_list_html(connfd, true);
    }
    else if(route == "/video/"){
        if(method != "GET")
            send_405_get(connfd);
        else
            send_list_html(connfd, false);
    }
    else{
        cout << "wrong route: \"" << route << "\"" << endl;
        send_404(connfd);
    }
}

void send_html(int connfd, FILE *file){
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
    strcat(header_buffer, file_buffer);
    if(send(connfd, header_buffer, strlen(header_buffer), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_list_html(int connfd, bool isfile){
    FILE *file;
    if(isfile)
        file = fopen("web/listf.rhtml", "r");
    else
        file = fopen("web/listv.rhtml", "r");
    char file_buffer[BUFFER_SIZE];
    memset(file_buffer, 0, BUFFER_SIZE);
    fread(file_buffer, sizeof(char), BUFFER_SIZE, file);
    fclose(file);
    string rhtml(file_buffer);
    string tag_f = "<?FILE_LIST?>";
    string tag_v = "<?VIDEO_LIST?>";
    size_t pos;
    if(isfile)
        pos = rhtml.find(tag_f);
    else
        pos = rhtml.find(tag_v);
    vector<string> list;
    DIR *dir;
    if(isfile)
        dir = opendir("web/files");
    else
        dir = opendir("web/videos");
    struct dirent *ent;
    while((ent = readdir(dir)) != NULL){
        if(ent->d_type == DT_REG)
            list.push_back(ent->d_name);
    }
    closedir(dir);
    string list_html;
    if(isfile){
        for(const string &filename : list)
            list_html += "<tr><td><a href=\"/api/file/" + filename + "\">" + filename + "</a></td></tr>\n";
        rhtml.replace(pos, tag_f.length(), list_html);
    }
    else{
        for(const string &filename : list)
            list_html += "<tr><td><a href=\"/video/" + filename + "\">" + filename + "</a></td></tr>\n";
        rhtml.replace(pos, tag_v.length(), list_html);
    }
    const char *response_header =
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: text/html\r\n"
        "Content-Length: %zu\r\n"
        "\r\n";
    char header_buffer[BUFFER_SIZE];
    snprintf(header_buffer, sizeof(header_buffer), response_header, rhtml.length());
    strcat(header_buffer, rhtml.c_str());
    if(send(connfd, header_buffer, strlen(header_buffer), 0) < 0){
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
    "Unauthorized\n";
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

void send_405_get(int client_fd){
    const char *response_405 =
    "HTTP/1.1 405 Method Not Allowed\r\n"
    "Server: CN2024Server /1.0\r\n"
    "Allow: GET\r\n"
    "Content-Length: 0\r\n"
    "\r\n";
    if(send(client_fd, response_405, strlen(response_405), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_405_post(int client_fd){
    const char *response_405 =
    "HTTP/1.1 405 Method Not Allowed\r\n"
    "Server: CN2024Server /1.0\r\n"
    "Allow: POST\r\n"
    "Content-Length: 0\r\n"
    "\r\n";
    if(send(client_fd, response_405, strlen(response_405), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

unsigned char *base64_decode(const char *data_original, size_t input_length, size_t *output_length){
    const unsigned char *data = (const unsigned char *)data_original;
    if (decoding_table == NULL) build_decoding_table();
    if (input_length % 4 != 0) return NULL;
    *output_length = input_length / 4 * 3;
    if (data[input_length - 1] == '=') (*output_length)--;
    if (data[input_length - 2] == '=') (*output_length)--;
    unsigned char *decoded_data = (unsigned char *)malloc(*output_length);
    if (decoded_data == NULL) return NULL;
    for (size_t i = 0, j = 0; i < input_length;) {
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