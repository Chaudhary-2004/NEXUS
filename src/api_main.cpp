
#include <iostream>
#include <string>
#include <vector>
#include <cstring>
#include <cerrno>
#include <stdexcept>
#include <atomic>
#include <cstdint>
#include <memory>

#include <nlohmann/json.hpp>

#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "queue/job_queue.h"
#include "worker/worker_pool.h"
#include "scheduler/job_scheduler.h"
#include "core/job.h"
#include "database/database.h"

#include "http_parser.hpp"
#include "http_router.hpp"


#include <array>
#include <random>
#include <sstream>
#include <iomanip>

using namespace std;
using json = nlohmann::json;


// =====================================================
// CONFIGURATION
// =====================================================

constexpr int PORT = 8080;
constexpr size_t MAX_REQUEST_SIZE = 1024 * 1024;
constexpr size_t WORKER_COUNT = 4;


// =====================================================
// SEND COMPLETE HTTP RESPONSE
// =====================================================

bool send_all(int client_fd, const string& response)
{
    size_t sent = 0;

    while (sent < response.size())
    {
        ssize_t bytes = send(
            client_fd,
            response.data() + sent,
            response.size() - sent,
            MSG_NOSIGNAL
        );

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


// =====================================================
// HTTP RESPONSE GENERATION
// =====================================================

void send_response(
    int client_fd,
    const HttpResponse& res
)
{
    string response =
        "HTTP/1.1 " + to_string(res.status) + " " +
        res.status_text + "\r\n" +

        "Content-Type: " + res.content_type + "\r\n" +

        "Content-Length: " +
        to_string(res.body.size()) + "\r\n" +

        "Connection: close\r\n" +

        "\r\n" +

        res.body;

    send_all(client_fd, response);
}


void send_response(
    int client_fd,
    int status,
    const string& status_text,
    const string& body
)
{
    HttpResponse res{
        status,
        status_text,
        "text/plain; charset=utf-8",
        body
    };

    send_response(client_fd, res);
}


// =====================================================
// JOB STATUS CONVERSION
// =====================================================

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


// =====================================================
// JOB TYPE CONVERSION
// =====================================================

string job_type_to_string(JobType type)
{
    switch (type)
    {
        case JobType::SUM_RANGE:
            return "SUM_RANGE";

        case JobType::PYTHON_SCRIPT:
            return "PYTHON_SCRIPT";

        case JobType::ML_TRAINING:
            return "ML_TRAINING";

        case JobType::ML_INFERENCE:
            return "ML_INFERENCE";

        case JobType::DATA_PROCESSING:
            return "DATA_PROCESSING";

        case JobType::NATIVE_EXECUTABLE:
            return "NATIVE_EXECUTABLE";

        case JobType::CODE_COMPILATION:
            return "CODE_COMPILATION";

        case JobType::AUTOMATED_TESTING:
            return "AUTOMATED_TESTING";
    }

    return "UNKNOWN";
}


// =====================================================
// CONVERT JOB OBJECT INTO JSON
// =====================================================


json job_to_json(const shared_ptr<Job>& job)
{
    // Take one local copy of the result.
    auto job_result = job->get_result();

    json response = {

        {"job_id", job->get_spec().id},

        {"operation",
         job_type_to_string(job->get_spec().type)},

        {"status",
         job_status_to_string(job->get_status())},

        {"attempt_count",
         job->get_attempt_count()},

        {"worker_id",
         job->get_worker_id()},

        {"error",
         job->get_error()},

        {"result", nullptr},

        {"exit_code", nullptr},

        {"output", ""},

        {"stderr", ""},

        {"execution_error", ""},

        {"output_files", json::array()}
    };

    if (job_result.has_value())
    {
        const auto& result = job_result.value();

        response["result"] =
            result.numeric_result
                ? json(*result.numeric_result)
                : json(nullptr);

        response["exit_code"] =
            result.exit_code;

        response["output"] =
            result.output;

        response["stderr"] =
            result.standard_error;

        response["execution_error"] =
            result.error;

        response["output_files"] =
            result.output_files;
    }

    return response;
}



// =====================================================
// CONVERT PERSISTED MYSQL JOB INTO JSON
// =====================================================

json persisted_job_to_json(const PersistedJob& job)
{
    // Convert the stored payload string back into JSON.
    json payload = json::object();

    if (!job.payload.empty())
    {
        payload = json::parse(job.payload, nullptr, false);

        // If the stored payload is invalid JSON,
        // preserve it as a string instead.
        if (payload.is_discarded())
        {
            payload = job.payload;
        }
    }

    json response = {

        {"job_id", job.job_id},

        {"operation", job.job_type},

        {"status", job.status},

        {"attempt_count", job.attempt_count},

        {"max_attempts", job.max_attempts},

        {"priority", job.priority},

        {"worker_id", job.worker_id},

        {"payload", payload},

        {"error", job.error},

        {"result", nullptr},

        {"exit_code", nullptr},

        {"output", job.output},

        {"stderr", ""},

        {"execution_error", job.error},

        {"output_files", json::array()},

        {"created_at", job.created_at},

        {"started_at", job.started_at},

        {"completed_at", job.completed_at}
    };

    return response;
}

// =====================================================
// MAIN
// =====================================================


string generate_job_id()
{
    random_device rd;

    array<uint8_t, 16> bytes{};

    for (auto& b : bytes)
    {
        b = static_cast<uint8_t>(rd() & 0xFF);
    }

    // UUID version 4
    bytes[6] = (bytes[6] & 0x0F) | 0x40;

    // UUID variant
    bytes[8] = (bytes[8] & 0x3F) | 0x80;

    stringstream ss;

    ss << "job-"
       << hex << setfill('0');

    for (size_t i = 0; i < bytes.size(); i++)
    {
        ss << setw(2) << static_cast<int>(bytes[i]);

        if (i == 3 || i == 5 || i == 7 || i == 9)
        {
            ss << "-";
        }
    }

    return ss.str();
}

int main()
{
    cout << "\n";
    cout << "========================================\n";
    cout << "       NEXUS DISTRIBUTED COMPUTE ENGINE\n";
    cout << "========================================\n";


    // =================================================
    // 1. INITIALIZE DATABASE
    // =================================================

    Database database;

    try
    {
        database.connect();

        database.test_connection();
    }
    catch (const exception& e)
    {
        cerr << "Database initialization failed: "
             << e.what() << endl;

        return 1;
    }


    // =================================================
    // 2. INITIALIZE JOB QUEUE
    // =================================================

    JobQueue job_queue;


    // =================================================
    // 3. INITIALIZE WORKER POOL
    // =================================================

    WorkerPool worker_pool(
        job_queue,
        WORKER_COUNT,
        &database
    );


    // =================================================
    // 4. INITIALIZE JOB SCHEDULER
    // =================================================

    JobScheduler scheduler(
        worker_pool,
        database
    );


    cout << "\nNEXUS execution infrastructure initialized.\n";
    cout << "Worker threads: " << WORKER_COUNT << "\n";


    // =================================================
    // 5. CREATE TCP SERVER SOCKET
    // =================================================

    int server_fd = socket(
        AF_INET,
        SOCK_STREAM,
        0
    );

    if (server_fd == -1)
    {
        perror("socket failed");
        return 1;
    }


    // =================================================
    // 6. ENABLE ADDRESS REUSE
    // =================================================

    int opt = 1;

    if (setsockopt(
            server_fd,
            SOL_SOCKET,
            SO_REUSEADDR,
            &opt,
            sizeof(opt)
        ) == -1)
    {
        perror("setsockopt failed");

        close(server_fd);

        return 1;
    }


    // =================================================
    // 7. CONFIGURE SERVER ADDRESS
    // =================================================

    sockaddr_in server_addr{};

    server_addr.sin_family = AF_INET;

    server_addr.sin_port = htons(PORT);

    server_addr.sin_addr.s_addr =
        htonl(INADDR_LOOPBACK);


    // =================================================
    // 8. BIND SOCKET
    // =================================================

    if (bind(
            server_fd,
            (sockaddr*)&server_addr,
            sizeof(server_addr)
        ) == -1)
    {
        perror("bind failed");

        close(server_fd);

        return 1;
    }


    // =================================================
    // 9. START LISTENING
    // =================================================

    if (listen(server_fd, 10) == -1)
    {
        perror("listen failed");

        close(server_fd);

        return 1;
    }


    cout << "\n========================================\n";
    cout << "NEXUS API SERVER STARTED\n";
    cout << "Address: http://127.0.0.1:" << PORT << "\n";
    cout << "========================================\n";


    // =================================================
    // 10. INITIALIZE HTTP ROUTER
    // =================================================

    HttpRouter router;


    // =================================================
    // GET /
    // SERVER HEALTH CHECK
    // =================================================

    router.add_route(
        "GET",
        "/",
        [](const HttpRequest& request)
        {
            (void)request;

            return HttpResponse{
                200,
                "OK",
                "application/json",

                R"({"server":"NEXUS","status":"running"})"
            };
        }
    );


    // =================================================
    // GET /jobs
    // RETRIEVE ALL JOBS
    // =================================================


router.add_route(
    "GET",
    "/jobs",
    [&scheduler](const HttpRequest& request)
    {
        (void)request;

        try
        {
            // Retrieve ALL jobs from MySQL.
            auto jobs = scheduler.get_job_history();

            json job_list = json::array();

            for (const auto& job : jobs)
            {
                job_list.push_back(
                    persisted_job_to_json(job)
                );
            }

            json response = {

                {"total", jobs.size()},

                {"jobs", job_list}
            };

            return HttpResponse{
                200,
                "OK",
                "application/json",
                response.dump(4)
            };
        }
        catch (const exception& e)
        {
            json response = {
                {"error", e.what()}
            };

            return HttpResponse{
                500,
                "Internal Server Error",
                "application/json",
                response.dump()
            };
        }
    }
);



    // =================================================
    // POST /jobs
    // SUBMIT A NEW JOB
    // =================================================

    router.add_route(
        "POST",
        "/jobs",
        [&scheduler](const HttpRequest& request)
        {
            using json = nlohmann::json;

            

            try
            {
                // Parse incoming JSON

                json data = json::parse(
                    request.body
                );


                // Validate operation

                if (
                    !data.contains("operation") ||
                    !data["operation"].is_string()
                )
                {
                    return HttpResponse{
                        400,
                        "Bad Request",
                        "application/json",

                        R"({"error":"operation must be a string"})"
                    };
                }


                const string operation =
                    data["operation"].get<string>();


                JobType job_type;

                JobPayload payload;


                // Helper: required string

                auto required_string =
                    [&data](const string& key) -> string
                {
                    if (
                        !data.contains(key) ||
                        !data[key].is_string() ||
                        data[key].get<string>().empty()
                    )
                    {
                        throw invalid_argument(
                            key + " must be a non-empty string"
                        );
                    }

                    return data[key].get<string>();
                };


                // Helper: optional vector of strings

                auto string_vector =
                    [&data](const string& key) -> vector<string>
                {
                    vector<string> values;

                    if (!data.contains(key))
                        return values;

                    if (!data[key].is_array())
                    {
                        throw invalid_argument(
                            key + " must be an array of strings"
                        );
                    }

                    for (const auto& item : data[key])
                    {
                        if (!item.is_string())
                        {
                            throw invalid_argument(
                                key + " must contain only strings"
                            );
                        }

                        values.push_back(
                            item.get<string>()
                        );
                    }

                    return values;
                };


                // =====================================
                // SUM RANGE
                // =====================================

                if (operation == "SUM_RANGE")
                {
                    job_type = JobType::SUM_RANGE;

                    if (
                        !data.contains("start") ||
                        !data["start"].is_number_integer() ||
                        !data.contains("end") ||
                        !data["end"].is_number_integer()
                    )
                    {
                        throw invalid_argument(
                            "start and end must be integers"
                        );
                    }

                    long long start =
                        data["start"].get<long long>();

                    long long end =
                        data["end"].get<long long>();

                    if (start > end)
                    {
                        throw invalid_argument(
                            "start cannot be greater than end"
                        );
                    }

                    payload = SumPayload{
                        start,
                        end
                    };
                }


                // =====================================
                // PYTHON SCRIPT
                // =====================================

                else if (operation == "PYTHON_SCRIPT")
                {
                    job_type = JobType::PYTHON_SCRIPT;

                    payload = PythonPayload{
                        required_string("script_path"),
                        string_vector("arguments")
                    };
                }


                // =====================================
                // ML TRAINING
                // =====================================

                else if (operation == "ML_TRAINING")
                {
                    job_type = JobType::ML_TRAINING;

                    payload = MLTrainingPayload{
                        required_string("script_path"),
                        required_string("dataset_path"),
                        required_string("model_output_path"),
                        string_vector("parameters")
                    };
                }


                // =====================================
                // ML INFERENCE
                // =====================================

                else if (operation == "ML_INFERENCE")
                {
                    job_type = JobType::ML_INFERENCE;

                    payload = MLInferencePayload{
                        required_string("script_path"),
                        required_string("model_path"),
                        required_string("input_path")
                    };
                }


                // =====================================
                // DATA PROCESSING
                // =====================================

                else if (operation == "DATA_PROCESSING")
                {
                    job_type = JobType::DATA_PROCESSING;

                    payload = DataProcessingPayload{
                        required_string("script_path"),
                        required_string("input_path"),
                        required_string("output_path")
                    };
                }


                // =====================================
                // NATIVE EXECUTABLE
                // =====================================

                else if (operation == "NATIVE_EXECUTABLE")
                {
                    job_type = JobType::NATIVE_EXECUTABLE;

                    payload = NativeExecutablePayload{
                        required_string("executable_path"),
                        string_vector("arguments")
                    };
                }


                // =====================================
                // CODE COMPILATION
                // =====================================

                else if (operation == "CODE_COMPILATION")
                {
                    job_type = JobType::CODE_COMPILATION;

                    payload = CompilationPayload{
                        required_string("source_path"),
                        required_string("output_path"),
                        required_string("compiler")
                    };
                }


                // =====================================
                // AUTOMATED TESTING
                // =====================================

                else if (operation == "AUTOMATED_TESTING")
                {
                    job_type = JobType::AUTOMATED_TESTING;

                    payload = TestingPayload{
                        required_string("test_command"),
                        required_string("working_directory")
                    };
                }


                // =====================================
                // INVALID OPERATION
                // =====================================

                else
                {
                    return HttpResponse{
                        400,
                        "Bad Request",
                        "application/json",

                        R"({"error":"Unsupported operation"})"
                    };
                }


                // =====================================
                // CREATE JOB SPECIFICATION
                // =====================================

               const string job_id = generate_job_id();


                JobSpec spec{
                    job_id,
                    job_type,
                    JobPriority::NORMAL,
                    payload,
                    3
                };


                // =====================================
                // SUBMIT THROUGH SCHEDULER
                // =====================================

                auto job = scheduler.submit_job(spec);


                // =====================================
                // RETURN RESPONSE
                // =====================================

                json response = {

                    {"job_id", job->get_spec().id},

                    {"status", "SUBMITTED"},

                    {"operation", operation}
                };

                return HttpResponse{
                    202,
                    "Accepted",
                    "application/json",
                    response.dump()
                };
            }


            // Invalid JSON

            catch (const json::parse_error&)
            {
                return HttpResponse{
                    400,
                    "Bad Request",
                    "application/json",

                    R"({"error":"Invalid JSON"})"
                };
            }


            // Invalid payload

            catch (const invalid_argument& e)
            {
                json response = {
                    {"error", e.what()}
                };

                return HttpResponse{
                    400,
                    "Bad Request",
                    "application/json",
                    response.dump()
                };
            }


            // Other errors

            catch (const exception& e)
            {
                json response = {
                    {"error", e.what()}
                };

                return HttpResponse{
                    500,
                    "Internal Server Error",
                    "application/json",
                    response.dump()
                };
            }
        }
    );


    // =================================================
    // GET /jobs/{id}
    // RETRIEVE INDIVIDUAL JOB
    // =================================================

 
router.add_param_route(
    "GET",
    "/jobs/{id}",

    [&scheduler](
        const HttpRequest&,
        const HttpRouter::Params& params
    )
    {
        try
        {
            string job_id = params.at("id");

            // Retrieve the job from MySQL using its ID.
            auto job = scheduler.get_historical_job(job_id);

            if (!job.has_value())
            {
                return HttpResponse{
                    404,
                    "Not Found",
                    "application/json",
                    R"({"error":"Job not found"})"
                };
            }

            json response = persisted_job_to_json(
                job.value()
            );

            return HttpResponse{
                200,
                "OK",
                "application/json",
                response.dump()
            };
        }
        catch (const exception& e)
        {
            json response = {
                {"error", e.what()}
            };

            return HttpResponse{
                500,
                "Internal Server Error",
                "application/json",
                response.dump()
            };
        }
    }
);


    // =================================================
    // DELETE /jobs/{id}
    // CANCEL JOB
    // =================================================

    router.add_param_route(
        "DELETE",
        "/jobs/{id}",

        [&scheduler](
            const HttpRequest&,
            const HttpRouter::Params& params
        )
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

                    R"({"error":"Job not found"})"
                };
            }


            // Attempt cancellation

            if (!scheduler.cancel_job(id))
            {
                return HttpResponse{
                    409,
                    "Conflict",
                    "application/json",

                    R"({"error":"Job cannot be cancelled; it may already be running or finished"})"
                };
            }


            json response = {

                {"job_id", id},

                {"status", "CANCELLED"}
            };

            return HttpResponse{
                200,
                "OK",
                "application/json",
                response.dump()
            };
        }
    );


    cout << "\nAll API routes registered successfully!\n";


    // =================================================
    // 11. ACCEPT CLIENT CONNECTIONS
    // =================================================

    while (true)
    {
        sockaddr_in client_addr{};

        socklen_t client_len =
            sizeof(client_addr);


        int client_fd = accept(
            server_fd,
            (sockaddr*)&client_addr,
            &client_len
        );


        if (client_fd == -1)
        {
            if (errno == EINTR)
                continue;

            perror("accept failed");

            continue;
        }


        cout << "\nClient connected: "
             << inet_ntoa(client_addr.sin_addr)
             << "\n";


        // =============================================
        // RECEIVE HTTP REQUEST
        // =============================================

        string raw_request;

        char buffer[4096];

        bool receive_error = false;

        bool request_too_large = false;

        bool invalid_length = false;

        size_t expected_size = 0;

        bool headers_received = false;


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
                0
            );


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


            raw_request.append(
                buffer,
                static_cast<size_t>(bytes)
            );


            // =========================================
            // CHECK HTTP HEADERS
            // =========================================

            if (!headers_received)
            {
                size_t header_end =
                    raw_request.find("\r\n\r\n");


                if (header_end != string::npos)
                {
                    headers_received = true;

                    HttpRequest temp_request;


                    if (!parse_http_request(
                            raw_request,
                            temp_request
                        ))
                    {
                        invalid_length = true;

                        break;
                    }


                    auto it =
                        temp_request.headers.find(
                            "content-length"
                        );


                    size_t body_length = 0;


                    if (it != temp_request.headers.end())
                    {
                        try
                        {
                            size_t pos = 0;

                            unsigned long long value =
                                stoull(it->second, &pos);


                            if (
                                pos != it->second.size() ||
                                value > MAX_REQUEST_SIZE
                            )
                            {
                                invalid_length = true;

                                break;
                            }


                            body_length =
                                static_cast<size_t>(value);
                        }
                        catch (const exception&)
                        {
                            invalid_length = true;

                            break;
                        }
                    }


                    expected_size =
                        header_end + 4 + body_length;
                }
            }


            // =========================================
            // CHECK COMPLETE REQUEST
            // =========================================

            if (
                headers_received &&
                raw_request.size() >= expected_size
            )
            {
                break;
            }
        }


        // =============================================
        // HANDLE REQUEST RECEIVING ERRORS
        // =============================================

        if (request_too_large)
        {
            send_response(
                client_fd,
                413,
                "Payload Too Large",
                "Request too large"
            );
        }

        else if (invalid_length)
        {
            send_response(
                client_fd,
                400,
                "Bad Request",
                "Invalid HTTP request or Content-Length"
            );
        }

        else if (receive_error)
        {
            send_response(
                client_fd,
                500,
                "Internal Server Error",
                "Failed to receive request"
            );
        }

        else if (!headers_received)
        {
            send_response(
                client_fd,
                400,
                "Bad Request",
                "Incomplete HTTP headers"
            );
        }

        else if (raw_request.size() < expected_size)
        {
            send_response(
                client_fd,
                400,
                "Bad Request",
                "Incomplete HTTP request body"
            );
        }

        else
        {
            // =========================================
            // PARSE HTTP REQUEST
            // =========================================

            HttpRequest request;


            if (!parse_http_request(
                    raw_request,
                    request
                ))
            {
                send_response(
                    client_fd,
                    400,
                    "Bad Request",
                    "Invalid HTTP request"
                );
            }

            else
            {
                cout << "\n========== HTTP REQUEST ==========\n";

                cout << "Method  : "
                     << request.method << "\n";

                cout << "Path    : "
                     << request.path << "\n";

                cout << "Version : "
                     << request.version << "\n";


                cout << "\nHeaders:\n";

                for (const auto& [key, value] : request.headers)
                {
                    cout << key << " : "
                         << value << "\n";
                }


                cout << "\nBody:\n";

                cout << request.body << "\n";

                cout << "==================================\n";


                // =====================================
                // ROUTE DISPATCH
                // =====================================

                HttpResponse response =
                    router.dispatch(request);


                // =====================================
                // SEND RESPONSE TO CLIENT
                // =====================================

                send_response(
                    client_fd,
                    response
                );
            }
        }


        // =============================================
        // CLOSE CLIENT CONNECTION
        // =============================================

        close(client_fd);

        cout << "Client disconnected.\n";
    }


    // Server socket cleanup (normally reached only
    // if the accept loop is changed to terminate).

    close(server_fd);

    return 0;
}
