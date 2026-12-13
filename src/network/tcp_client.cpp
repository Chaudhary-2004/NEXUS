#include "network/tcp_client.h"

#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

#include <stdexcept>

using namespace std;

TCPClient::~TCPClient()
{
    disconnect();
}

void TCPClient::connect_to_server(const string& ip, uint16_t port)
{
    if (socket_fd != -1)
        throw runtime_error("Client is already connected");

    socket_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (socket_fd == -1)
        throw runtime_error("Failed to create client socket");

    sockaddr_in server_address{};

    server_address.sin_family = AF_INET;
    server_address.sin_port = htons(port);

    if (inet_pton(AF_INET, ip.c_str(), &server_address.sin_addr) <= 0)
    {
        disconnect();
        throw runtime_error("Invalid server IP address");
    }

    if (connect(socket_fd, (sockaddr*)&server_address,
                sizeof(server_address)) == -1)
    {
        disconnect();
        throw runtime_error("Failed to connect to server");
    }
}

int TCPClient::get_socket() const
{
    return socket_fd;
}

void TCPClient::disconnect()
{
    if (socket_fd != -1)
    {
        close(socket_fd);
        socket_fd = -1;
    }
}