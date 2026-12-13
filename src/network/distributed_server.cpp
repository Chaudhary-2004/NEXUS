
#include "network/distributed_server.h"

#include <iostream>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;

// =========================================
// CONSTRUCTOR AND DESTRUCTOR
// =========================================

DistributedServer::DistributedServer(uint16_t port)
    : server(port)
{
}

DistributedServer::~DistributedServer()
{
    stop();
}

// =========================================
// START SERVER
// =========================================

void DistributedServer::start()
{
    if (running)
        return;

    server.start();

    running = true;

    accept_thread = thread(&DistributedServer::accept_loop, this);

    cout << "NEXUS distributed server started\n";
}

// =========================================
// ACCEPT WORKER CONNECTIONS
// =========================================

void DistributedServer::accept_loop()
{
    while (running)
    {
        try
        {
            int client_fd = server.accept_connection();

            if (!running)
            {
                close(client_fd);
                break;
            }

            cout << "New worker connection received\n";

            worker_threads.emplace_back(
                &DistributedServer::handle_worker,
                this,
                client_fd);
        }
        catch (const exception &e)
        {
            if (running)
                cerr << "Accept error: " << e.what() << "\n";

            break;
        }
    }
}

// =========================================
// HANDLE REMOTE WORKER
// =========================================

void DistributedServer::handle_worker(int client_fd)
{
    string worker_id;

    try
    {
        // First message must be worker registration.
        NetworkMessage message = receive_message(client_fd);

        if (message.type != MessageType::REGISTER)
            throw runtime_error("Expected worker registration message");

        WorkerRegistration registration =
            deserialize_registration(message.payload);

        worker_id = registration.worker_id;

        {
            lock_guard<mutex> lock(workers_mutex);

            if (workers.count(worker_id) > 0)
                throw runtime_error("Worker ID is already registered");

            workers[worker_id] = client_fd;
        }

        // Confirm successful registration.
        send_message(
            client_fd,
            MessageType::REGISTER_ACK,
            {});

        cout << "Worker registered: " << worker_id << "\n";

        // Keep handling messages from this worker.
        while (running)
        {
            NetworkMessage incoming = receive_message(client_fd);

            if (incoming.type == MessageType::HEARTBEAT)
            {
                continue;
            }
            else if (incoming.type == MessageType::JOB_RESULT)
            {
                JobResult result =
                    deserialize_job_result(incoming.payload);

                shared_ptr<Job> job;

                {
                    lock_guard<mutex> lock(jobs_mutex);

                    auto it = active_jobs.find(result.job_id);

                    if (it == active_jobs.end())
                        throw runtime_error("Unknown job result received");

                    job = it->second;
                }

                if (result.result.exit_code == 0)
                {
                    job->mark_succeeded(result.result);

                    cout << "Job " << result.job_id
                         << " succeeded.\n";

                    if (result.result.numeric_result.has_value())
                    {
                        cout << "Numeric result: "
                             << result.result.numeric_result.value()
                             << "\n";
                    }

                    if (!result.result.output.empty())
                    {
                        cout << "Output:\n"
                             << result.result.output << "\n";
                    }
                }
                else
                {
                    job->mark_failed(result.result);

                    cerr << "Job " << result.job_id
                         << " failed: "
                         << result.result.error << "\n";

                    if (!result.result.output.empty())
                    {
                        cerr << "Output:\n"
                             << result.result.output << "\n";
                    }
                }

                // Now that the job has reached its final status,
                // remove it from the active jobs map.
                {
                    lock_guard<mutex> lock(jobs_mutex);
                    active_jobs.erase(result.job_id);
                }

                // Notify threads waiting for remote jobs.
                jobs_cv.notify_all();
            }
            else if (incoming.type == MessageType::SHUTDOWN)
            {
                cout << "Worker requested shutdown: "
                     << worker_id << "\n";

                break;
            }
            else
            {
                throw runtime_error("Unexpected message from worker");
            }
        }
    }
    catch (const exception &e)
    {
        if (running)
        {
            cerr << "Worker connection error";

            if (!worker_id.empty())
                cerr << " (" << worker_id << ")";

            cerr << ": " << e.what() << "\n";
        }
    }

    // Remove disconnected worker from registry.
    if (!worker_id.empty())
    {
        lock_guard<mutex> lock(workers_mutex);

        auto it = workers.find(worker_id);

        if (it != workers.end() && it->second == client_fd)
            workers.erase(it);
    }

    close(client_fd);

    if (!worker_id.empty())
        cout << "Worker disconnected: " << worker_id << "\n";
}

// =========================================
// STOP SERVER
// =========================================

void DistributedServer::stop()
{
    if (!running)
        return;

    cout << "STOP 1: Starting shutdown\n";

    running = false;

    server.stop();
    cout << "STOP 2: Server socket closed\n";

    if (accept_thread.joinable())
        accept_thread.join();

    cout << "STOP 3: Accept thread joined\n";

    {
        lock_guard<mutex> lock(workers_mutex);

        for (const auto &entry : workers)
            ::shutdown(entry.second, SHUT_RDWR);
    }

    cout << "STOP 4: Worker sockets shutdown\n";

    for (auto &t : worker_threads)
    {
        if (t.joinable())
            t.join();
    }

    cout << "STOP 5: Worker threads joined\n";

    worker_threads.clear();

    {
        lock_guard<mutex> lock(workers_mutex);
        workers.clear();
    }

    cout << "NEXUS distributed server stopped\n";
}

// =========================================
// GET WORKER COUNT
// =========================================

size_t DistributedServer::get_worker_count()
{
    lock_guard<mutex> lock(workers_mutex);
    return workers.size();
}

// =========================================
// DISPATCH JOB TO REMOTE WORKER
// =========================================

void DistributedServer::dispatch_job(
    const string &worker_id,
    const shared_ptr<Job> &job)
{
    if (!job)
        throw invalid_argument("Cannot dispatch a null job");

    // Find the connected worker.
    int worker_fd = -1;

    {
        lock_guard<mutex> lock(workers_mutex);

        auto it = workers.find(worker_id);

        if (it == workers.end())
            throw runtime_error("Worker not found");

        worker_fd = it->second;
    }

    // Get original job details.
    const JobSpec &spec = job->get_spec();

    // Register the job before dispatching it.
    {
        lock_guard<mutex> lock(jobs_mutex);

        if (active_jobs.count(spec.id) > 0)
            throw runtime_error("Job is already active");

        active_jobs[spec.id] = job;
    }

    try
    {
        // Convert Job into network JobAssignment.
        JobAssignment assignment{};

        assignment.job_id = spec.id;
        assignment.job_type = spec.type;
        assignment.priority = spec.priority;

        // Copy the complete variant payload.
        assignment.payload = spec.payload;

        assignment.max_attempts = spec.max_attempts;

        // Update original job lifecycle.
        job->mark_queued();
        job->mark_running(worker_id);

        assignment.attempt_count = job->get_attempt_count();

        // Serialize job.
        vector<uint8_t> data =
            serialize_job_assignment(assignment);

        // Send job to remote worker.
        send_message(
            worker_fd,
            MessageType::JOB_ASSIGN,
            data);
    }
    catch (...)
    {
        {
            lock_guard<mutex> lock(jobs_mutex);
            active_jobs.erase(spec.id);
        }

        jobs_cv.notify_all();
        throw;
    }

    cout << "Job " << spec.id
         << " assigned to worker "
         << worker_id << "\n";
}

// =========================================
// JOB EXECUTOR INTERFACE
// =========================================

// Submit a job to an available remote worker.
void DistributedServer::submit(shared_ptr<Job> job)
{
    if (!job)
        throw invalid_argument("Cannot submit a null job");

    string worker_id;

    {
        lock_guard<mutex> lock(workers_mutex);

        if (workers.empty())
            throw runtime_error("No remote workers available");

        // Select the first registered worker.
        worker_id = workers.begin()->first;
    }

    dispatch_job(worker_id, job);
}

// Cancellation is not implemented yet.
bool DistributedServer::cancel_job(const string& job_id)
{
    (void)job_id;
    return false;
}

// Wait until all remote jobs finish.
void DistributedServer::wait_idle()
{
    unique_lock<mutex> lock(jobs_mutex);

    jobs_cv.wait(lock, [this]()
                 { return active_jobs.empty(); });
}

// Shutdown the distributed server.
void DistributedServer::shutdown()
{
    stop();
}
