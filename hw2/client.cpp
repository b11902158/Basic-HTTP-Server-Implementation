#include<stdio.h>
#include<stdlib.h>
#include<string.h>
#include<sys/socket.h> 
#include<arpa/inet.h>
#include<sys/ioctl.h>
#include<net/if.h>
#include<unistd.h>
#include <stdbool.h>
#include <netdb.h>
#include <sys/stat.h>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <random>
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
string generate_boundary(string content);
string url_Encode(string url);
bool send_file(int sockfd, string filepath, string myhost, string user_and_passwd, bool isvideo, bool is_authorized);
bool get_file(int sockfd, string filename, string myhost, string user_and_passwd, bool is_authorized);
char buffer[BUFFER_SIZE];
struct sockaddr_in addr;
int main(int argc , char *argv[]){
    struct stat info;
    if(stat("files", &info) == -1)
        mkdir("files", 0755);
    if(argc != 3 && argc != 4){
        fprintf(stderr, "Usage: ./client [host] [port] [username:password]\n");
        return -1;
    }
    int sockfd;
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
    string myhost = string(argv[1]) + ":" + string(argv[2]);
    string user_and_passwd;
    bool is_authorized = false;
    if(argc == 4){
        size_t output_length;
        char *encode = base64_encode((unsigned char*)argv[3], strlen(argv[3]), &output_length);
        user_and_passwd = string(encode, output_length);
        string autho_request = 
            "GET /upload/file HTTP/1.1\r\n"
            "Host: " + myhost + "\r\n"
            "User-Agent: CN2024Client/1.0\r\n"
            "Connection: keep-alive\r\n"
            "Authorization: Basic " + user_and_passwd + "\r\n"
            "\r\n";
        connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
        if(send(sockfd, autho_request.c_str(), autho_request.length(), 0) < 0){
            ERR_EXIT("send()");
        }
        connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
        if((read(sockfd, buffer, BUFFER_SIZE)) < 0){
            ERR_EXIT("read()");
        }
        string autho_response(buffer);
        size_t end_of_line = autho_response.find("\r\n");
        string status = autho_response.substr(0, end_of_line);
        if(autho_response.find("401") != string::npos){
            fprintf(stderr, "Invalid user or wrong password.\n");
            close(sockfd);
            return -1;
        }
        is_authorized = true;
    }
    string input;
    string command;
    string filename;
    while(1){
        cout << "> ";
        getline(cin, input);
        size_t spacePos = input.find(' ');
        if(spacePos != string::npos){
            command = input.substr(0, spacePos);
            filename = input.substr(spacePos + 1);
        }
        else{
            command = input;
            filename = "";
        }
        if(command == "put"){
            if(filename.empty())
                cerr << "Usage: put [file]" << endl;
            else{
                bool is_succeed = send_file(sockfd, filename, myhost, user_and_passwd, false, is_authorized);
                if(is_succeed)
                    cout << "Command succeeded." << endl;
                else
                    cerr << "Command failed." << endl;
            }
        }
        else if(command == "putv"){
            if(filename.empty())
                cerr << "Usage: putv [file]" << endl;
            else{
                bool is_succeed = send_file(sockfd, filename, myhost, user_and_passwd, true, is_authorized);
                if(is_succeed)
                    cout << "Command succeeded." << endl;
                else
                    cerr << "Command failed." << endl;
            }
        }
        else if(command == "get"){
            if(filename.empty())
                cerr << "Usage: get [file]" << endl;
            else{
                bool is_succeed = get_file(sockfd, filename, myhost, user_and_passwd, is_authorized);
                if(is_succeed)
                    cout << "Command succeeded." << endl;
                else
                    cerr << "Command failed." << endl;
            }
        }
        else if(command == "quit"){
            close(sockfd);
            cout << "Bye." << endl;
            return 0;
        }
        else{
            cerr << "Command Not Found." << endl;
        }
    }
    close(sockfd);
    return 0;
}

bool send_file(int sockfd, string filepath, string myhost, string user_and_passwd, bool isvideo, bool is_authorized){
    FILE *file = fopen(filepath.c_str(), "rb");
    if(file == NULL)
        return false;
    memset(buffer, 0, BUFFER_SIZE);
    size_t bytes_read = fread(buffer, sizeof(char), BUFFER_SIZE, file);
    fclose(file);
    string filename = filepath.substr(filepath.find_last_of("/")+1);
    string content(buffer, bytes_read);
    string boundary = generate_boundary(content);
    string contentType; 
    size_t extent_pos = filepath.find_last_of(".");
    if(extent_pos == string::npos){
        contentType = "text/plain";
    }
    else{
        string extension = filepath.substr(extent_pos);
        if(extension == ".html" || extension == ".rhtml")
            contentType = "text/html";
        else if(extension == ".mp4" || extension == ".m4v")
            contentType = "video/mp4";
        else if(extension == ".m4s")
            contentType = "video/iso.segment";
        else if(extension == ".m4a")
            contentType = "audio/mp4";
        else if(extension == ".mpd")
            contentType = "application/dash+xml";
        else
            contentType = "text/plain";
    }
    string api;
    if(isvideo)
        api = "/api/video";
    else
        api = "/api/file";
    string body =
        "--" + boundary + "\r\n"
        "Content-Disposition: form-data; name=\"upfile\"; filename=\""+ filename +"\"\r\n"
        "Content-Type: " + contentType + "\r\n"
        "\r\n" + content + "\r\n"
        "--" + boundary + "--\r\n\r\n";
    string request = 
        "POST " + api + " HTTP/1.1\r\n"
        "Host: " + myhost + "\r\n"
        "User-Agent: CN2024Client/1.0\r\n"
        "Connection: keep-alive\r\n";
    if(is_authorized)
        request += 
        "Authorization: Basic " + user_and_passwd + "\r\n";
    request +=
        "Content-Type: multipart/form-data; boundary=" + boundary + "\r\n"
        "Content-Length: " + to_string(body.length()) + "\r\n"
        "\r\n" + body;
    connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
    if(send(sockfd, request.c_str(), request.length(), 0) < 0){
        ERR_EXIT("send()");
    }
    connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
    size_t n = read(sockfd, buffer, BUFFER_SIZE);
    string response(buffer,n);
    size_t end_of_line = response.find("\r\n");
    string status = response.substr(0, end_of_line);
    if(response.find("200") != string::npos)
        return true;
    else
        return false;
    
}

bool get_file(int sockfd, string filename, string myhost, string user_and_passwd, bool is_authorized){
    string filename_encoded = url_Encode(filename);
    string api = "/api/file/" + filename_encoded;
    string request = 
        "GET " + api + " HTTP/1.1\r\n"
        "Host: " + myhost + "\r\n"
        "User-Agent: CN2024Client/1.0\r\n"
        "Connection: keep-alive\r\n";
    if(is_authorized)
        request += 
        "Authorization: Basic " + user_and_passwd + "\r\n";
    request += "\r\n";
    connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
    if(send(sockfd, request.c_str(), request.length(), 0) < 0){
        ERR_EXIT("send()");
    }
    string response = "";
    connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
    size_t n = read(sockfd, buffer, BUFFER_SIZE);
    response += string(buffer,n);
    while(response.find("\r\n\r\n") == string::npos){
        connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
        n = read(sockfd, buffer, BUFFER_SIZE);
        response += string(buffer,n);
    }
    size_t headerEnd = response.find("\r\n\r\n");
    string headers = response.substr(0, headerEnd + 4);
    string content_length = "Content-Length: ";
    size_t clen_pos = response.find(content_length);
    if(clen_pos != string::npos){
        clen_pos += content_length.length();
        size_t clen_end = response.find("\r\n", clen_pos);
        string clen = response.substr(clen_pos, clen_end - clen_pos);
        while(response.length() < headers.length() + stoi(clen)){
            connect(sockfd, (struct sockaddr*)&addr, sizeof(addr));
            n = read(sockfd, buffer, BUFFER_SIZE);
            response += string(buffer,n);
        }
    }
    size_t end_of_line = response.find("\r\n");
    string status = response.substr(0, end_of_line);
    string filepath = "files/" + filename;
    if(response.find("200") != string::npos){
        FILE *file = fopen(filepath.c_str(), "wb");
        string content = response.substr(headerEnd + 4);
        fwrite(content.c_str(), sizeof(char), content.length(), file);
        fclose(file);
        return true;
    }
    else
        return false;
}

string generate_boundary(string content){
    string chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    random_device rd;
    mt19937 generator(rd());
    uniform_int_distribution<size_t> distribution(0, chars.size() - 1);
    string boundary = "----Boundary";
    for (size_t i = 0; i < 20; i++) {
        boundary += chars[distribution(generator)];
    }
    while(content.find(boundary) != string::npos){
        boundary = "----Boundary";
        for (size_t i = 0; i < 20; i++) {
            boundary += chars[distribution(generator)];
        }
    }
    return boundary;
}

string url_Encode(string url){
    ostringstream encoded;
    for (const char c : url){
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~' || c == '/')
            encoded << c;
        else
            encoded << '%' << setw(2) << setfill('0') << hex << uppercase << int((unsigned char)c);
    }
    return encoded.str();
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