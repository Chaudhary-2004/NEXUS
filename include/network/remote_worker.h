#ifndef REMOTE_WORKER_H
#define REMOTE_WORKER_H

#include "network/protocol.h"
#include "network/tcp_client.h"
#include <atomic>
#include <string>

class RemoteWorker
{
private:
    std::string worker_id;
    TCPClient client;
    std::atomic<bool> stopping{false};
public:
    RemoteWorker(const std::string& id);

    void connect_to_server(const std::string& host, int port);
    void register_worker();
    
    void run();
    void disconnect();
};

#endif