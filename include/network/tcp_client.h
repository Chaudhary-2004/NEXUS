#ifndef TCP_CLIENT_H
#define TCP_CLIENT_H

#include <string>
#include <cstdint>

class TCPClient
{
private:
    int socket_fd = -1;

public:
    TCPClient() = default;

    ~TCPClient();

    TCPClient(const TCPClient&) = delete;
    TCPClient& operator=(const TCPClient&) = delete;

    void connect_to_server(const std::string& ip, uint16_t port);

    int get_socket() const;

    void disconnect();
};

#endif