
#include <iostream>
#include <string>
#include <cstring>
#include <cerrno>
#include <stdexcept>
#include <atomic>
#include <nlohmann/json.hpp>
#include "queue/job_queue.h"
#include "worker/worker_pool.h"
#include "scheduler/job_scheduler.h"
#include "core/job.h"
#include <cstdint>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "http_parser.hpp"
#include "http_router.hpp"
using namespace std;

constexpr int PORT = 8080;
constexpr size_t MAX_REQUEST_SIZE = 1024 * 1024;

// Send the complete HTTP response
bool send_all(int client_fd, const string &response)
{
    size_t sent = 0;

    while (sent < response.size())
    {
        ssize_t bytes = send(
            client_fd,
            response.data() + sent,
            response.size() - sent,
            MSG_NOSIGNAL);

        if (bytes == -1)
        {
            if (errno == EINTR)
                continue;

            perror("send failed");
            return false;
        }

        if (bytes == 0)
            return false;

        sent += bytes;
    }

    return true;
}

// Construct and send an HTTP response

void send_response(
    int client_fd,
    const HttpResponse &res)
{
    string response =
        "HTTP/1.1 " + to_string(res.status) + " " + res.status_text + "\r\n"
                                                                      "Content-Type: " +
        res.content_type + "\r\n"
                           "Content-Length: " +
        to_string(res.body.size()) + "\r\n"
                                     "Connection: close\r\n"
                                     "\r\n" +
        res.body;

    send_all(client_fd, response);
}

void send_response(
    int client_fd,
    int status,
    const string &status_text,
    const string &body)
{
    HttpResponse res{
        status,
        status_text,
        "text/plain; charset=utf-8",
        body};

    send_response(client_fd, res);
}

string job_status_to_string(JobStatus status)
{
    switch (status)
    {
    case JobStatus::SUBMITTED:
        return "SUBMITTED";
    case JobStatus::QUEUED:
        return "QUEUED";
    case JobStatus::RUNNING:
        return "RUNNING";
    case JobStatus::RETRYING:
        return "RETRYING";
    case JobStatus::SUCCEEDED:
        return "SUCCEEDED";
    case JobStatus::FAILED:
        return "FAILED";
    case JobStatus::CANCELLED:
        return "CANCELLED";
    }

    return "UNKNOWN";
}

string job_type_to_string(JobType type)
{
    switch (type)
    {
    case JobType::SUM_RANGE: return "SUM_RANGE";
    case JobType::PYTHON_SCRIPT: return "PYTHON_SCRIPT";
    case JobType::ML_TRAINING: return "ML_TRAINING";
    case JobType::ML_INFERENCE: return "ML_INFERENCE";
    case JobType::DATA_PROCESSING: return "DATA_PROCESSING";
    case JobType::NATIVE_EXECUTABLE: return "NATIVE_EXECUTABLE";
    case JobType::CODE_COMPILATION: return "CODE_COMPILATION";
    case JobType::AUTOMATED_TESTING: return "AUTOMATED_TESTING";
    }

    return "UNKNOWN";
}

nlohmann::json job_to_json(const shared_ptr<Job> &job)
{
    using json = nlohmann::json;

    json response = {
        {"job_id", job->get_spec().id},
        {"operation", job_type_to_string(job->get_spec().type)},
        {"status", job_status_to_string(job->get_status())},
        {"attempt_count", job->get_attempt_count()},
        {"worker_id", job->get_worker_id()},
        {"error", job->get_error()},
        {"result", nullptr},
        {"exit_code", nullptr},
        {"output", ""},
        {"stderr", ""},
        {"execution_error", ""},
        {"output_files", json::array()}};

    if (job->get_result().has_value())
    {
        const auto &result = job->get_result().value();

        response["result"] = result.numeric_result
                                 ? json(*result.numeric_result)
                                 : json(nullptr);
        response["exit_code"] = result.exit_code;
        response["output"] = result.output;
        response["stderr"] = result.standard_error;
        response["execution_error"] = result.error;
        response["output_files"] = result.output_files;
    }

    return response;
}

// Start the API server
int main()
{
    // 1. Create TCP socket
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd == -1)
    {
        perror("socket failed");
        return 1;
    }

    // 2. Enable address reuse
    int opt = 1;

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
                   &opt, sizeof(opt)) == -1)
    {
        perror("setsockopt failed");
        close(server_fd);
        return 1;
    }

    // 3. Configure server address
    sockaddr_in server_addr{};

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(PORT);
    server_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    // 4. Bind
    if (bind(server_fd,
             (sockaddr *)&server_addr,
             sizeof(server_addr)) == -1)
    {
        perror("bind failed");
        close(server_fd);
        return 1;
    }

    // 5. Listen
    if (listen(server_fd, 10) == -1)
    {
        perror("listen failed");
        close(server_fd);
        return 1;
    }

    // Initialize NEXUS execution infrastructure
    JobQueue job_queue;

    WorkerPool worker_pool(job_queue, 4);

    JobScheduler scheduler(worker_pool);

    HttpRouter router;

    // GET /
    router.add_route(
        "GET",
        "/",
        [](const HttpRequest &request)
        {
            (void)request;

            return HttpResponse{
                200,
                "OK",
                "application/json",
                R"({"server":"NEXUS","status":"running"})"};
        });

    // GET /jobs
    router.add_route(
        "GET",
        "/jobs",
        [&scheduler](const HttpRequest &request)
        {
            (void)request;

            // Retrieve all registered jobs
            auto jobs = scheduler.get_all_jobs();

            nlohmann::json job_list = nlohmann::json::array();

            // Convert each Job into JSON
            for (const auto &job : jobs)
            {
                job_list.push_back(job_to_json(job));
            }

            // Construct final response
            nlohmann::json response = {
                {"total", jobs.size()},
                {"jobs", job_list}};

            return HttpResponse{
                200,
                "OK",
                "application/json",
                response.dump(4)};
        });

    router.add_param_route(
        "DELETE",
        "/jobs/{id}",
        [&scheduler](const HttpRequest &,
                     const HttpRouter::Params &params)
        {
            string id = params.at("id");

            auto job = scheduler.get_job(id);

            // Job does not exist
            if (!job)
            {
                return HttpResponse{
                    404,
                    "Not Found",
                    "application/json",
                    R"({"error":"Job not found"})"};
            }

            // Attempt cancellation
            if (!scheduler.cancel_job(id))
            {
                return HttpResponse{
                    409,
                    "Conflict",
                    "application/json",
                    R"({"error":"Job cannot be cancelled; it may already be running or finished"})"};
            }

            return HttpResponse{
                200,
                "OK",
                "application/json",
                nlohmann::json{
                    {"job_id", id},
                    {"status", "CANCELLED"}}
                    .dump()};
        });

    // POST /jobs
    router.add_route(
        "POST",
        "/jobs",
        [&scheduler](const HttpRequest &request)
        {
            using json = nlohmann::json;

            // Generate unique job IDs within this server process.
            static atomic<uint64_t> next_job_id{1};

            try
            {
                // 1. Parse incoming JSON.
                json data = json::parse(request.body);

                // 2. Validate the operation field.
                if (!data.contains("operation") || !data["operation"].is_string())
                {
                    return HttpResponse{
                        400, "Bad Request", "application/json",
                        R"({"error":"operation must be a string"})"};
                }

                const string operation = data["operation"].get<string>();
                JobType job_type;
                JobPayload payload;

                // Helper: read a required, non-empty string field.
                auto required_string = [&data](const string &key) -> string
                {
                    if (!data.contains(key) || !data[key].is_string() ||
                        data[key].get<string>().empty())
                    {
                        throw invalid_argument(key + " must be a non-empty string");
                    }
                    return data[key].get<string>();
                };

                // Helper: read an optional array of strings.
                // Missing fields are treated as an empty vector.
                auto string_vector = [&data](const string &key) -> vector<string>
                {
                    vector<string> values;
                    if (!data.contains(key))
                        return values;

                    if (!data[key].is_array())
                        throw invalid_argument(key + " must be an array of strings");

                    for (const auto &item : data[key])
                    {
                        if (!item.is_string())
                            throw invalid_argument(key + " must contain only strings");
                        values.push_back(item.get<string>());
                    }
                    return values;
                };

                // 3. Construct the operation-specific payload.
                if (operation == "SUM_RANGE")
                {
                    job_type = JobType::SUM_RANGE;

                    if (!data.contains("start") || !data["start"].is_number_integer() ||
                        !data.contains("end") || !data["end"].is_number_integer())
                    {
                        throw invalid_argument("start and end must be integers");
                    }

                    const long long start = data["start"].get<long long>();
                    const long long end = data["end"].get<long long>();

                    if (start > end)
                        throw invalid_argument("start cannot be greater than end");

                    payload = SumPayload{start, end};
                }
                else if (operation == "PYTHON_SCRIPT")
                {
                    job_type = JobType::PYTHON_SCRIPT;
                    payload = PythonPayload{
                        required_string("script_path"),
                        string_vector("arguments")};
                }
                else if (operation == "ML_TRAINING")
                {
                    job_type = JobType::ML_TRAINING;
                    payload = MLTrainingPayload{
                        required_string("script_path"),
                        required_string("dataset_path"),
                        required_string("model_output_path"),
                        string_vector("parameters")};
                }
                else if (operation == "ML_INFERENCE")
                {
                    job_type = JobType::ML_INFERENCE;
                    payload = MLInferencePayload{
                        required_string("script_path"),
                        required_string("model_path"),
                        required_string("input_path")};
                }
                else if (operation == "DATA_PROCESSING")
                {
                    job_type = JobType::DATA_PROCESSING;
                    payload = DataProcessingPayload{
                        required_string("script_path"),
                        required_string("input_path"),
                        required_string("output_path")};
                }
                else if (operation == "NATIVE_EXECUTABLE")
                {
                    job_type = JobType::NATIVE_EXECUTABLE;
                    payload = NativeExecutablePayload{
                        required_string("executable_path"),
                        string_vector("arguments")};
                }
                else if (operation == "CODE_COMPILATION")
                {
                    job_type = JobType::CODE_COMPILATION;
                    payload = CompilationPayload{
                        required_string("source_path"),
                        required_string("output_path"),
                        required_string("compiler")};
                }
                else if (operation == "AUTOMATED_TESTING")
                {
                    job_type = JobType::AUTOMATED_TESTING;
                    payload = TestingPayload{
                        required_string("test_command"),
                        required_string("working_directory")};
                }
                else
                {
                    return HttpResponse{
                        400, "Bad Request", "application/json",
                        R"({"error":"Unsupported operation"})"};
                }

                // 4. Construct one generic JobSpec for every operation.
                const string job_id =
                    "job-" + to_string(next_job_id.fetch_add(1));

                JobSpec spec{
                    job_id,
                    job_type,
                    JobPriority::NORMAL,
                    payload,
                    3};

                // 5. Submit through the existing scheduler pipeline.
                auto job = scheduler.submit_job(spec);

                // 6. Return the submitted job information.
                json response = {
                    {"job_id", job->get_spec().id},
                    {"status", "SUBMITTED"},
                    {"operation", operation}};

                return HttpResponse{
                    202, "Accepted", "application/json", response.dump()};
            }
            catch (const json::parse_error &)
            {
                return HttpResponse{
                    400, "Bad Request", "application/json",
                    R"({"error":"Invalid JSON"})"};
            }
            catch (const invalid_argument &e)
            {
                json response = {{"error", e.what()}};
                return HttpResponse{
                    400, "Bad Request", "application/json", response.dump()};
            }
            catch (const exception &e)
            {
                json response = {{"error", e.what()}};
                return HttpResponse{
                    500, "Internal Server Error", "application/json", response.dump()};
            }
        });

    // GET /jobs/{id}
    router.add_param_route(
        "GET",
        "/jobs/{id}",
        [&scheduler](const HttpRequest &,
                     const HttpRouter::Params &params)
        {

            // 1. Extract job ID from URL
            string job_id = params.at("id");

            // 2. Find job in JobScheduler
            auto job = scheduler.get_job(job_id);

            if (!job)
            {
                return HttpResponse{
                    404,
                    "Not Found",
                    "application/json",
                    R"({"error":"Job not found"})"};
            }

            // Both list and detail responses share the same job shape.
            nlohmann::json response = job_to_json(job);

            return HttpResponse{
                200,
                "OK",
                "application/json",
                response.dump()};
        });

    cout << "API routes registered successfully!\n";

    // 6. Accept client connections
    while (true)
    {
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);

        int client_fd = accept(
            server_fd,
            (sockaddr *)&client_addr,
            &client_len);

        if (client_fd == -1)
        {
            if (errno == EINTR)
                continue;

            perror("accept failed");
            continue;
        }

        cout << "\nClient connected: "
             << inet_ntoa(client_addr.sin_addr) << "\n";

        string raw_request;
        char buffer[4096];

        bool receive_error = false;
        bool request_too_large = false;
        bool invalid_length = false;

        size_t expected_size = 0;
        bool headers_received = false;

        // 7. Receive complete HTTP request
        while (true)
        {
            if (raw_request.size() >= MAX_REQUEST_SIZE)
            {
                request_too_large = true;
                break;
            }

            ssize_t bytes = recv(
                client_fd,
                buffer,
                sizeof(buffer),
                0);

            if (bytes == -1)
            {
                if (errno == EINTR)
                    continue;

                perror("recv failed");
                receive_error = true;
                break;
            }

            if (bytes == 0)
                break;

            raw_request.append(buffer, bytes);

            // Check whether headers have arrived
            if (!headers_received)
            {
                size_t header_end =
                    raw_request.find("\r\n\r\n");

                if (header_end != string::npos)
                {
                    headers_received = true;

                    HttpRequest temp_request;

                    if (!parse_http_request(
                            raw_request, temp_request))
                    {
                        invalid_length = true;
                        break;
                    }

                    auto it = temp_request.headers.find(
                        "content-length");

                    size_t body_length = 0;

                    if (it != temp_request.headers.end())
                    {
                        try
                        {
                            size_t pos = 0;

                            unsigned long long value =
                                stoull(it->second, &pos);

                            if (pos != it->second.size() ||
                                value > MAX_REQUEST_SIZE)
                            {
                                invalid_length = true;
                                break;
                            }

                            body_length = static_cast<size_t>(value);
                        }
                        catch (const exception &)
                        {
                            invalid_length = true;
                            break;
                        }
                    }

                    expected_size =
                        header_end + 4 + body_length;
                }
            }

            // Entire request has arrived
            if (headers_received &&
                raw_request.size() >= expected_size)
            {
                break;
            }
        }

        // 8. Handle receiving errors
        if (request_too_large)
        {
            send_response(client_fd, 413,
                          "Payload Too Large",
                          "Request too large");
        }
        else if (invalid_length)
        {
            send_response(client_fd, 400,
                          "Bad Request",
                          "Invalid HTTP request or Content-Length");
        }
        else if (receive_error)
        {
            send_response(client_fd, 500,
                          "Internal Server Error",
                          "Failed to receive request");
        }
        else
        {
            // 9. Parse HTTP request
            HttpRequest request;

            if (!parse_http_request(raw_request, request))
            {
                send_response(client_fd, 400,
                              "Bad Request",
                              "Invalid HTTP request");
            }
            else
            {
                cout << "\n========== HTTP REQUEST ==========\n";

                cout << "Method  : " << request.method << "\n";
                cout << "Path    : " << request.path << "\n";
                cout << "Version : " << request.version << "\n";

                cout << "\nHeaders:\n";

                for (const auto &[key, value] : request.headers)
                {
                    cout << key << " : " << value << "\n";
                }

                cout << "\nBody:\n";
                cout << request.body << "\n";

                cout << "==================================\n";

                // Dispatch request to the appropriate API route
                HttpResponse response = router.dispatch(request);

                send_response(client_fd, response);
            }
        }

        // 10. Close client connection
        close(client_fd);

        cout << "Client disconnected.\n";
    }

    close(server_fd);

    return 0;
}