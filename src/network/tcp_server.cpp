#include "network/tcp_server.h"

#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <arpa/inet.h>

#include <stdexcept>
#include <cstring>

using namespace std;

TCPServer::TCPServer(uint16_t p)
    : port(p)
{
}

TCPServer::~TCPServer()
{
    stop();
}

void TCPServer::start()
{
    if (server_fd != -1)
        return;

    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd == -1)
        throw runtime_error("Failed to create server socket");

    int opt = 1;

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
                   &opt, sizeof(opt)) == -1)
    {
        stop();
        throw runtime_error("Failed to configure server socket");
    }

    sockaddr_in server_address{};

    server_address.sin_family = AF_INET;
    server_address.sin_addr.s_addr = INADDR_ANY;
    server_address.sin_port = htons(port);

    if (bind(server_fd, (sockaddr*)&server_address,
             sizeof(server_address)) == -1)
    {
        stop();
        throw runtime_error("Failed to bind server socket");
    }

    if (listen(server_fd, 10) == -1)
    {
        stop();
        throw runtime_error("Failed to listen on server socket");
    }
}

int TCPServer::accept_connection()
{
    if (server_fd == -1)
        throw runtime_error("Server has not been started");

    int client_fd = accept(server_fd, nullptr, nullptr);

    if (client_fd == -1)
        throw runtime_error("Failed to accept connection");

    return client_fd;
}

void TCPServer::stop()
{
     if (server_fd != -1)
    {
        // Wake up any thread blocked inside accept().
        ::shutdown(server_fd, SHUT_RDWR);

        close(server_fd);
        server_fd = -1;
    }

}
