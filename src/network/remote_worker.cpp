
#include "network/remote_worker.h"
#include <sys/socket.h>
#include <iostream>
#include <stdexcept>
#include "worker/job_runner.h"
using namespace std;



RemoteWorker::RemoteWorker(const string &id)
    : worker_id(id)
{
    if (worker_id.empty())
        throw invalid_argument("Worker ID cannot be empty");
}

void RemoteWorker::connect_to_server(const string &host, int port)
{
    client.connect_to_server(host, port);

    cout << "Remote worker connected to server\n";
}

void RemoteWorker::register_worker()
{
    WorkerRegistration registration{worker_id};

    vector<uint8_t> data = serialize_registration(registration);

    send_message(
        client.get_socket(),
        MessageType::REGISTER,
        data);

    NetworkMessage response = receive_message(client.get_socket());

    if (response.type != MessageType::REGISTER_ACK)
        throw runtime_error("Worker registration failed");

    cout << "Worker registered: " << worker_id << "\n";
}

void RemoteWorker::run()
{
    cout << "Worker waiting for jobs...\n";

    while (!stopping)
    {
        NetworkMessage message;

        try
        {
            message = receive_message(client.get_socket());
        }
        catch (const exception &)
        {
            // disconnect() shuts down the socket to wake up recv().
            if (stopping)
                break;

            throw;
        }

        if (stopping)
            break;

        if (message.type == MessageType::SHUTDOWN)
        {
            cout << "Server requested worker shutdown\n";
            break;
        }

        if (message.type == MessageType::HEARTBEAT)
            continue;

        if (message.type != MessageType::JOB_ASSIGN)
            throw runtime_error("Unexpected message received by worker");

        JobAssignment job = deserialize_job_assignment(message.payload);

        cout << "Executing job: " << job.job_id << "\n";

        JobResult result{};
        result.job_id = job.job_id;

        try
        {
            result.result = run_job(
                job.job_type,
                job.payload);
        }
        catch (const exception &e)
        {
            result.result.exit_code = 1;
            result.result.error = e.what();
        }

        vector<uint8_t> result_data = serialize_job_result(result);

        send_message(
            client.get_socket(),
            MessageType::JOB_RESULT,
            result_data);

        cout << "Job completed: " << job.job_id << "\n";
    }

    // Close only after the worker loop has exited.
    client.disconnect();

    cout << "Worker thread stopped\n";
}

void RemoteWorker::disconnect()
{
    stopping = true;

    int fd = client.get_socket();

    if (fd != -1)
    {
        // Wake up the thread blocked inside recv().
        shutdown(fd, SHUT_RDWR);
    }

    cout << "Remote worker disconnect requested\n";
}
