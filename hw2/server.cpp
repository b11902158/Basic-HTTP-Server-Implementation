#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <poll.h>
#include <stdint.h>
#include <dirent.h>
#include <vector>
#include <string>
#include <cstring>
#include <map>
#include <fstream>
#include <iostream>
#include <sstream>
#include <filesystem>
using namespace std;

#define ERR_EXIT(a){ perror(a); exit(1); }
#define MAX_CONN 500
#define BUFFER_SIZE 210000000
#define SMALL_BUFFER_SIZE 4096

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

bool handle_request(int client_fd, string request);
void send_something(string headers, string body, int connfd, bool isAuthenticated);
void send_html(int connfd, FILE *file);
void send_files_list_html(int connfd);
void send_videos_list_html(int connfd);
void send_FileUploaded(int connfd, string headers, string body);
void send_VideoUploaded(int connfd, string headers, string body);
void play_video(int connfd, string dirpath);
void send_File(int connfd, FILE *file);
void send_Video(int connfd, FILE *file, string filepath);
void send_401(int client_fd);
void send_404(int client_fd);
void send_405_get(int client_fd);
void send_405_post(int client_fd);
char buffer[BUFFER_SIZE];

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
    for(int i = 1; i <= MAX_CONN; i++){
        fds[i].fd = -1;
    }
    int activity;
    string request;
    while(1){
        activity = poll(fds, MAX_CONN + 1, -1);
        if(activity < 0){
            ERR_EXIT("poll()");
        }
        if(fds[0].revents & POLLIN){
            if((connfd = accept(listenfd, (struct sockaddr *)&client_addr, (socklen_t*)&client_addr_len)) < 0){
                ERR_EXIT("accept()");
            }
            for(int i = 1; i <= MAX_CONN; i++){
                if(fds[i].fd == -1){
                    fds[i].fd = connfd;
                    fds[i].events = POLLIN;
                    break;
                }
            }
        }
        for(int i = 1; i <= MAX_CONN; i++){
            if(fds[i].revents & POLLIN){
                request.clear();
                memset(buffer, 0, BUFFER_SIZE);
                size_t n = read(connfd, buffer, BUFFER_SIZE);
                request += string(buffer,n);
                if(request.length() == 0){
                    cout << "client_fd: " << fds[i].fd  << " readsize: " << request.length() << endl;
                    close(fds[i].fd);
                    fds[i].fd = -1;
                }
                else{                    
                    while(request.find("\r\n\r\n") == string::npos){
                        memset(buffer, 0, BUFFER_SIZE);
                        size_t n = read(connfd, buffer, BUFFER_SIZE);
                        request += string(buffer,n);
                    }
                    size_t headerEnd = request.find("\r\n\r\n");
                    string headers = request.substr(0, headerEnd + 4);
                    string content_length = "Content-Length: ";
                    size_t clen_pos = request.find(content_length);
                    if(clen_pos != string::npos){
                        clen_pos += content_length.length();
                        size_t clen_end = request.find("\r\n", clen_pos);
                        string clen = request.substr(clen_pos, clen_end - clen_pos);
                        while(request.length() < headers.length() + stoi(clen)){
                            memset(buffer, 0, BUFFER_SIZE);
                            size_t n = read(connfd, buffer, BUFFER_SIZE);
                            request += string(buffer,n);
                        }
                    }
                    cout << "client_fd: " << fds[i].fd  << " readsize: " << request.length() << endl;
                    bool isclosed = handle_request(fds[i].fd, request);
                    if(isclosed){
                        close(fds[i].fd);
                        fds[i].fd = -1;
                    }
                }          
            }
        }
    }
    close(listenfd);
}

bool connection_is_close(string request){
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

bool check_authorize(string request, int client_fd){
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
        ifstream secret("secret");
        string line;
        while(getline(secret, line)){
            if(user_and_passwd == line){
                secret.close();
                return true;
            }
        }
        secret.close();
    }
    return false;
}

bool handle_request(int client_fd, string request){
    size_t headerEnd = request.find("\r\n\r\n");
    size_t headerLength = headerEnd + 4;
    string headers = request.substr(0, headerLength);
    string body = request.substr(headerLength);
    bool isclosed = connection_is_close(headers);
    bool isAuthenticated = check_authorize(headers, client_fd);
    send_something(headers, body, client_fd, isAuthenticated);
    return isclosed;
}

void send_something(string headers, string body, int connfd, bool isAuthenticated){
    size_t method_len = headers.find(" ");
    string method = headers.substr(0, method_len);
    size_t endPos = headers.find(" ", method_len+1);
    string route = headers.substr(method_len+1, endPos - method_len - 1);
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
            send_files_list_html(connfd);
    }
    else if(route == "/video/"){
        if(method != "GET")
            send_405_get(connfd);
        else
            send_videos_list_html(connfd);
    }
    else if(route.find("/video/") == 0){
        if(method != "GET")
            send_405_get(connfd);
        else{
            string dirpath = "web/videos/" + route.substr(7);
            struct stat info;
            if (stat(dirpath.c_str(), &info) != -1)
                play_video(connfd, dirpath);
            else
                send_404(connfd);
        }
    }
    else if(route == "/api/file"){
        size_t ismulti = headers.find("multipart/form-data");
        if(method != "POST" || ismulti == string::npos)
            send_405_post(connfd);
        else{
            if(isAuthenticated == false)
                send_401(connfd);
            else
                send_FileUploaded(connfd, headers, body);
        }
    }
    else if(route.find("/api/file/") == 0){
        if(method != "GET")
            send_405_get(connfd);
        else{
            string filepath = "web/files/" + route.substr(10);
            FILE *file = fopen(filepath.c_str(), "r");
            if(file != NULL)
                send_File(connfd, file);
            else
                send_404(connfd);
        }
    }
    else if(route == "/api/video"){
        size_t ismulti = headers.find("multipart/form-data");
        if(method != "POST" || ismulti == string::npos)
            send_405_post(connfd);
        else{
            if(isAuthenticated == false)
                send_401(connfd);
            else
                send_VideoUploaded(connfd, headers, body);
        }
    }
    else if(route.find("/api/video/") == 0){
        if(method != "GET")
            send_405_get(connfd);
        else{
            string filepath = "web/videos/" + route.substr(11);
            FILE *file = fopen(filepath.c_str(), "r");
            if(file != NULL)
                send_Video(connfd, file, filepath);
            else
                send_404(connfd);
        }
    }
    else{
        cout << "wrong route: \"" << route << "\"" << endl;
        send_404(connfd);
    }
}

void send_html(int connfd, FILE *file){
    char file_buffer[SMALL_BUFFER_SIZE];
    memset(file_buffer, 0, SMALL_BUFFER_SIZE);
    size_t bytes_read = fread(file_buffer, sizeof(char), SMALL_BUFFER_SIZE, file);
    fclose(file);
    const char *response_header =
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: text/html\r\n"
        "Content-Length: %zu\r\n"
        "\r\n";
    char header_buffer[SMALL_BUFFER_SIZE];
    snprintf(header_buffer, sizeof(header_buffer), response_header, bytes_read);
    strcat(header_buffer, file_buffer);
    if(send(connfd, header_buffer, strlen(header_buffer), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_files_list_html(int connfd){
    FILE *file = fopen("web/listf.rhtml", "r");
    char file_buffer[SMALL_BUFFER_SIZE];
    memset(file_buffer, 0, SMALL_BUFFER_SIZE);
    fread(file_buffer, sizeof(char), SMALL_BUFFER_SIZE, file);
    fclose(file);
    string rhtml(file_buffer);
    string tag_f = "<?FILE_LIST?>";
    string tag_v = "<?VIDEO_LIST?>";
    size_t pos = rhtml.find(tag_f);
    vector<string> list;
    DIR *dir = opendir("web/files");
    struct dirent *ent;
    while((ent = readdir(dir)) != NULL){
        if(ent->d_type == DT_REG)
            list.push_back(ent->d_name);
    }
    closedir(dir);
    string list_html;
    for(const string &filename : list)
        list_html += "<tr><td><a href=\"/api/file/" + filename + "\">" + filename + "</a></td></tr>\n";
    rhtml.replace(pos, tag_f.length(), list_html);
    const char *response_header =
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: text/html\r\n"
        "Content-Length: %zu\r\n"
        "\r\n";
    char header_buffer[SMALL_BUFFER_SIZE];
    snprintf(header_buffer, sizeof(header_buffer), response_header, rhtml.length());
    strcat(header_buffer, rhtml.c_str());
    if(send(connfd, header_buffer, strlen(header_buffer), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_videos_list_html(int connfd){
    FILE *file;
    file = fopen("web/listv.rhtml", "r");
    char file_buffer[SMALL_BUFFER_SIZE];
    memset(file_buffer, 0, SMALL_BUFFER_SIZE);
    fread(file_buffer, sizeof(char), SMALL_BUFFER_SIZE, file);
    fclose(file);
    string rhtml(file_buffer);
    string tag_v = "<?VIDEO_LIST?>";
    size_t pos = rhtml.find(tag_v);
    vector<string> list;
    DIR *dir = opendir("web/videos");
    struct dirent *ent;
    while((ent = readdir(dir)) != NULL){
        if(ent->d_type == DT_DIR && strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0)
            list.push_back(ent->d_name);
    }
    closedir(dir);
    string list_html;
    for(const string &filename : list)
        list_html += "<tr><td><a href=\"/video/" + filename + "\">" + filename + "</a></td></tr>\n";
    rhtml.replace(pos, tag_v.length(), list_html);
    const char *response_header =
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: text/html\r\n"
        "Content-Length: %zu\r\n"
        "\r\n";
    char header_buffer[SMALL_BUFFER_SIZE];
    snprintf(header_buffer, sizeof(header_buffer), response_header, rhtml.length());
    strcat(header_buffer, rhtml.c_str());
    if(send(connfd, header_buffer, strlen(header_buffer), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void play_video(int connfd, string dirpath){
    string videoname = dirpath.substr(11);
    string mpd = "\"/api/video/" + videoname + "/dash.mpd\"";
    FILE *file;
    file = fopen("web/player.rhtml", "r");
    char file_buffer[SMALL_BUFFER_SIZE];
    memset(file_buffer, 0, SMALL_BUFFER_SIZE);
    fread(file_buffer, sizeof(char), SMALL_BUFFER_SIZE, file);
    fclose(file);
    string rhtml(file_buffer);
    string tag_v = "<?VIDEO_NAME?>";
    string tag_m = "<?MPD_PATH?>";
    size_t pos = rhtml.find(tag_v);
    rhtml.replace(pos, tag_v.length(), videoname);
    pos = rhtml.find(tag_m);
    rhtml.replace(pos, tag_m.length(), mpd);
    const char *response_header =
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: text/html\r\n"
        "Content-Length: %zu\r\n"
        "\r\n";
    char header_buffer[SMALL_BUFFER_SIZE];
    snprintf(header_buffer, sizeof(header_buffer), response_header, rhtml.length());
    strcat(header_buffer, rhtml.c_str());
    if(send(connfd, header_buffer, strlen(header_buffer), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_FileUploaded(int connfd, string headers, string body){
    size_t boundary_pos = headers.find("boundary=");
    boundary_pos += 9;
    size_t boundary_end = headers.find("\n", boundary_pos);
    boundary_end++;
    string boundary = headers.substr(boundary_pos, boundary_end - boundary_pos);
    boundary = "--" + boundary;
    size_t pos = 0;
    while ((pos = body.find(boundary, pos)) != string::npos){
        size_t next_part = body.find(boundary, pos + boundary.length());
        if (next_part == string::npos)
            break;
        string sub = body.substr(pos, next_part - pos);
        size_t sub_header_end = sub.find("\r\n\r\n");
        sub_header_end += 4;
        string sub_headers = sub.substr(0, sub_header_end);
        string sub_body = sub.substr(sub_header_end);
        size_t filename_pos = sub_headers.find("filename=\"");
        if (filename_pos != string::npos){
            filename_pos += 10;
            size_t filename_end = sub_headers.find("\"", filename_pos);
            string filename = sub_headers.substr(filename_pos, filename_end - filename_pos);
            ofstream outfile("web/files/" + filename, ios::binary);
            sub_body.erase(sub_body.size() - 2);
            outfile.write(sub_body.c_str(), sub_body.size());
            outfile.close();
        }
        pos = next_part;
    }
    const char *response_200 =
    "HTTP/1.1 200 OK\r\n"
    "Server: CN2024Server/1.0\r\n"
    "Content-Type: text/plain\r\n"
    "Content-Length: 14\r\n"
    "\r\n"
    "File Uploaded\n";
    if(send(connfd, response_200, strlen(response_200), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_VideoUploaded(int connfd, string headers, string body){
    string filename;
    size_t boundary_pos = headers.find("boundary=");
    boundary_pos += 9;
    size_t boundary_end = headers.find("\n", boundary_pos);
    boundary_end++;
    string boundary = headers.substr(boundary_pos, boundary_end - boundary_pos);
    boundary = "--" + boundary;
    size_t pos = 0;
    while ((pos = body.find(boundary, pos)) != string::npos){
        size_t next_part = body.find(boundary, pos + boundary.length());
        if (next_part == string::npos)
            break;
        string sub = body.substr(pos, next_part - pos);
        size_t sub_header_end = sub.find("\r\n\r\n");
        sub_header_end += 4;
        string sub_headers = sub.substr(0, sub_header_end);
        string sub_body = sub.substr(sub_header_end);
        size_t filename_pos = sub_headers.find("filename=\"");
        if (filename_pos != string::npos){
            filename_pos += 10;
            size_t filename_end = sub_headers.find("\"", filename_pos);
            filename = sub_headers.substr(filename_pos, filename_end - filename_pos);
            ofstream outfile("web/tmp/" + filename, ios::binary);
            sub_body.erase(sub_body.size() - 2);
            outfile.write(sub_body.c_str(), sub_body.size());
            outfile.close();
        }
        pos = next_part;
    }
    string videoname = filename.substr(0, filename.find_last_of("."));
    string command =
    "mkdir -p \"web/videos/" + videoname + "\" && "
    "ffmpeg -re -i \"web/tmp/" + filename + "\" -c:a aac -c:v libx264 "
    "-map 0 -b:v:1 6M -s:v:1 1920x1080 -profile:v:1 high "
    "-map 0 -b:v:0 144k -s:v:0 256x144 -profile:v:0 baseline "
    "-bf 1 -keyint_min 120 -g 120 -sc_threshold 0 -b_strategy 0 "
    "-ar:a:1 22050 -use_timeline 1 -use_template 1 "
    "-adaptation_sets \"id=0,streams=v id=1,streams=a\" -f dash "
    "web/videos/" + videoname + "/dash.mpd "
    "> /dev/null 2>&1 &";
    system(command.c_str());
    const char *response_200 =
    "HTTP/1.1 200 OK\r\n"
    "Server: CN2024Server/1.0\r\n"
    "Content-Type: text/plain\r\n"
    "Content-Length: 15\r\n"
    "\r\n"
    "Video Uploaded\n";
    if(send(connfd, response_200, strlen(response_200), 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_File(int connfd, FILE *file){
    memset(buffer, 0, BUFFER_SIZE);
    size_t bytes_read = fread(buffer, sizeof(char), BUFFER_SIZE, file);
    fclose(file);
    string content(buffer, bytes_read);
    const char *response_header =
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: text/plain\r\n"
        "Content-Length: %zu\r\n"
        "\r\n";
    memset(buffer, 0, BUFFER_SIZE);
    snprintf(buffer, BUFFER_SIZE, response_header, bytes_read);
    string header(buffer);
    string response = header + content;
    if(send(connfd, response.c_str(), header.length() + bytes_read, 0) < 0){
        ERR_EXIT("send()");
    }
    return;
}

void send_Video(int connfd, FILE *file, string filepath){
    memset(buffer, 0, BUFFER_SIZE);
    size_t bytes_read = fread(buffer, sizeof(char), BUFFER_SIZE, file);
    fclose(file);
    string content(buffer, bytes_read);
    string extension = filepath.substr(filepath.find_last_of("."));
    string contentType; 
    if(extension == ".mp4" || extension == ".m4v")
        contentType = "video/mp4";
    else if(extension == ".m4s")
        contentType = "video/iso.segment";
    else if(extension == ".m4a")
        contentType = "audio/mp4";
    else if(extension == ".mpd")
        contentType = "application/dash+xml";
    string header = 
        "HTTP/1.1 200 OK\r\n"
        "Server: CN2024Server/1.0\r\n"
        "Content-Type: " + contentType + "\r\n"
        "Content-Length: " + to_string(bytes_read) + "\r\n"
        "\r\n";
    string response = header + content;
    cout << header.length()+bytes_read << endl;
    if(send(connfd, response.c_str(), header.length() + bytes_read, 0) < 0){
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