#ifndef TCP_SERVER_H
#define TCP_SERVER_H

#include <string>
#include <cstdint>

class TCPServer
{
private:
    int server_fd = -1;
    uint16_t port;

public:
    explicit TCPServer(uint16_t port);

    ~TCPServer();

    TCPServer(const TCPServer&) = delete;
    TCPServer& operator=(const TCPServer&) = delete;

    void start();

    int accept_connection();

    void stop();
};

#endif