
#include "network/protocol.h"

#include <arpa/inet.h>
#include <sys/socket.h>

#include <limits>
#include <cstdint>
#include <stdexcept>
#include <cstring>
#include <cerrno>
#include <type_traits>
#include <variant>
#include <bit>

using namespace std;

namespace
{
    constexpr size_t HEADER_SIZE = 8;

    // =========================================
    // SOCKET HELPERS
    // =========================================

    void send_all(int fd, const uint8_t *data, size_t size)
    {
        size_t sent = 0;

        while (sent < size)
        {
            ssize_t n = send(fd, data + sent, size - sent, MSG_NOSIGNAL);

            if (n < 0)
            {
                if (errno == EINTR)
                    continue;

                throw runtime_error("Failed to send network data");
            }

            if (n == 0)
                throw runtime_error("Connection closed while sending");

            sent += static_cast<size_t>(n);
        }
    }

    void receive_all(int fd, uint8_t *data, size_t size)
    {
        size_t received = 0;

        while (received < size)
        {
            ssize_t n = recv(fd, data + received,
                             size - received, 0);

            if (n < 0)
            {
                if (errno == EINTR)
                    continue;

                throw runtime_error("Failed to receive network data");
            }

            if (n == 0)
                throw runtime_error("Connection closed by peer");

            received += static_cast<size_t>(n);
        }
    }

    // =========================================
    // INTEGER SERIALIZATION
    // =========================================

    void append_u32(vector<uint8_t> &data, uint32_t value)
    {
        value = htonl(value);

        const uint8_t *p = reinterpret_cast<const uint8_t *>(&value);

        data.insert(data.end(), p, p + sizeof(value));
    }

    void append_u64(vector<uint8_t> &data, uint64_t value)
    {
        for (int i = 7; i >= 0; i--)
            data.push_back(static_cast<uint8_t>(value >> (i * 8)));
    }

    uint32_t read_u32(const vector<uint8_t> &data, size_t &pos)
    {
        if (pos > data.size() || data.size() - pos < 4)
            throw runtime_error("Invalid serialized message");

        uint32_t value;

        memcpy(&value, data.data() + pos, 4);

        pos += 4;

        return ntohl(value);
    }

    uint64_t read_u64(const vector<uint8_t> &data, size_t &pos)
    {
        if (pos > data.size() || data.size() - pos < 8)
            throw runtime_error("Invalid serialized message");

        uint64_t value = 0;

        for (int i = 0; i < 8; i++)
            value = (value << 8) | data[pos++];

        return value;
    }

    // =========================================
    // STRING SERIALIZATION
    // =========================================

    void append_string(vector<uint8_t> &data, const string &value)
    {
        if (value.size() > MAX_PAYLOAD_SIZE)
            throw invalid_argument("String is too large");

        append_u32(data, static_cast<uint32_t>(value.size()));

        data.insert(data.end(), value.begin(), value.end());
    }

    string read_string(const vector<uint8_t> &data, size_t &pos)
    {
        uint32_t size = read_u32(data, pos);

        if (pos > data.size() || size > data.size() - pos)
            throw runtime_error("Invalid serialized string");

        string value(data.begin() + pos, data.begin() + pos + size);

        pos += size;

        return value;
    }

    // =========================================
    // STRING VECTOR SERIALIZATION
    // =========================================

    void append_string_vector(
        vector<uint8_t> &data,
        const vector<string> &values)
    {
        append_u32(data, static_cast<uint32_t>(values.size()));

        for (const string &value : values)
            append_string(data, value);
    }

    vector<string> read_string_vector(
        const vector<uint8_t> &data,
        size_t &pos)
    {
        uint32_t count = read_u32(data, pos);

        // Every string requires at least 4 bytes
        // for its length field.
        if (pos > data.size() ||
            count > (data.size() - pos) / 4)
        {
            throw runtime_error("Invalid string vector size");
        }

        vector<string> values;

        values.reserve(count);

        for (uint32_t i = 0; i < count; i++)
            values.push_back(read_string(data, pos));

        return values;
    }

    // =========================================
    // VALIDATION HELPER
    // =========================================

    void ensure_consumed(const vector<uint8_t> &data, size_t pos)
    {
        if (pos != data.size())
            throw runtime_error("Unexpected trailing serialized data");
    }

    // =========================================
    // SIGNED INTEGER CONVERSION
    // =========================================

    void append_i64(vector<uint8_t> &data, long long value)
    {
        append_u64(data, bit_cast<uint64_t>(value));
    }

    long long read_i64(const vector<uint8_t> &data, size_t &pos)
    {
        return bit_cast<long long>(read_u64(data, pos));
    }
}

// =============================================
// MESSAGE TRANSMISSION
// =============================================

void send_message(
    int socket_fd,
    MessageType type,
    const vector<uint8_t> &payload)
{
    if (payload.size() > MAX_PAYLOAD_SIZE)
        throw invalid_argument("Payload exceeds maximum allowed size");

    uint8_t header[HEADER_SIZE];

    uint16_t version = htons(PROTOCOL_VERSION);
    uint16_t message_type = htons(static_cast<uint16_t>(type));
    uint32_t payload_size = htonl(static_cast<uint32_t>(payload.size()));

    memcpy(header, &version, sizeof(version));
    memcpy(header + 2, &message_type, sizeof(message_type));
    memcpy(header + 4, &payload_size, sizeof(payload_size));

    send_all(socket_fd, header, HEADER_SIZE);

    if (!payload.empty())
        send_all(socket_fd, payload.data(), payload.size());
}

NetworkMessage receive_message(int socket_fd)
{
    uint8_t header[HEADER_SIZE];

    receive_all(socket_fd, header, HEADER_SIZE);

    uint16_t version;
    uint16_t message_type;
    uint32_t payload_size;

    memcpy(&version, header, sizeof(version));
    memcpy(&message_type, header + 2, sizeof(message_type));
    memcpy(&payload_size, header + 4, sizeof(payload_size));

    version = ntohs(version);
    message_type = ntohs(message_type);
    payload_size = ntohl(payload_size);

    if (version != PROTOCOL_VERSION)
        throw runtime_error("Unsupported protocol version");

    if (payload_size > MAX_PAYLOAD_SIZE)
        throw runtime_error("Received payload exceeds maximum size");

    if (message_type < static_cast<uint16_t>(MessageType::REGISTER) ||
        message_type > static_cast<uint16_t>(MessageType::ERROR))
    {
        throw runtime_error("Invalid message type");
    }

    NetworkMessage message;

    message.type = static_cast<MessageType>(message_type);
    message.payload.resize(payload_size);

    if (payload_size > 0)
        receive_all(socket_fd, message.payload.data(), payload_size);

    return message;
}

// =============================================
// WORKER REGISTRATION
// =============================================

vector<uint8_t> serialize_registration(
    const WorkerRegistration &registration)
{
    vector<uint8_t> data;

    append_string(data, registration.worker_id);

    return data;
}

WorkerRegistration deserialize_registration(
    const vector<uint8_t> &data)
{
    size_t pos = 0;

    WorkerRegistration registration;

    registration.worker_id = read_string(data, pos);

    ensure_consumed(data, pos);

    if (registration.worker_id.empty())
        throw runtime_error("Worker ID cannot be empty");

    return registration;
}

// =============================================
// JOB ASSIGNMENT SERIALIZATION
// =============================================

vector<uint8_t> serialize_job_assignment(const JobAssignment &job)
{
    vector<uint8_t> data;

    append_string(data, job.job_id);

    append_u32(data, static_cast<uint32_t>(job.job_type));
    append_u32(data, static_cast<uint32_t>(job.priority));

    append_u32(data, static_cast<uint32_t>(job.max_attempts));
    append_u32(data, static_cast<uint32_t>(job.attempt_count));

    // Serialize the correct payload according to its variant type.
    visit(
        [&](const auto &payload)
        {
            using T = decay_t<decltype(payload)>;

            if constexpr (is_same_v<T, SumPayload>)
            {
                if (job.job_type != JobType::SUM_RANGE)
                    throw invalid_argument("Job type and payload mismatch");

                append_i64(data, payload.start);
                append_i64(data, payload.end);
            }
            else if constexpr (is_same_v<T, PythonPayload>)
            {
                if (job.job_type != JobType::PYTHON_SCRIPT)
                    throw invalid_argument("Job type and payload mismatch");

                append_string(data, payload.script_path);
                append_string_vector(data, payload.arguments);
            }
            else if constexpr (is_same_v<T, MLTrainingPayload>)
            {
                if (job.job_type != JobType::ML_TRAINING)
                    throw invalid_argument("Job type and payload mismatch");

                append_string(data, payload.script_path);
                append_string(data, payload.dataset_path);
                append_string(data, payload.model_output_path);
                append_string_vector(data, payload.parameters);
            }
            else if constexpr (is_same_v<T, MLInferencePayload>)
            {
                if (job.job_type != JobType::ML_INFERENCE)
                    throw invalid_argument("Job type and payload mismatch");

                append_string(data, payload.script_path);
                append_string(data, payload.model_path);
                append_string(data, payload.input_path);
            }
            else if constexpr (is_same_v<T, DataProcessingPayload>)
            {
                if (job.job_type != JobType::DATA_PROCESSING)
                    throw invalid_argument("Job type and payload mismatch");

                append_string(data, payload.script_path);
                append_string(data, payload.input_path);
                append_string(data, payload.output_path);
            }
            else if constexpr (is_same_v<T, NativeExecutablePayload>)
            {
                if (job.job_type != JobType::NATIVE_EXECUTABLE)
                    throw invalid_argument("Job type and payload mismatch");

                append_string(data, payload.executable_path);
                append_string_vector(data, payload.arguments);
            }
            else if constexpr (is_same_v<T, CompilationPayload>)
            {
                if (job.job_type != JobType::CODE_COMPILATION)
                    throw invalid_argument("Job type and payload mismatch");

                append_string(data, payload.source_path);
                append_string(data, payload.output_path);
                append_string(data, payload.compiler);
            }
            else if constexpr (is_same_v<T, TestingPayload>)
            {
                if (job.job_type != JobType::AUTOMATED_TESTING)
                    throw invalid_argument("Job type and payload mismatch");

                append_string(data, payload.test_command);
                append_string(data, payload.working_directory);
            }
        },
        job.payload
    );

    if (data.size() > MAX_PAYLOAD_SIZE)
        throw invalid_argument("Job assignment exceeds maximum payload size");

    return data;
}

// =============================================
// JOB ASSIGNMENT DESERIALIZATION
// =============================================

JobAssignment deserialize_job_assignment(
    const vector<uint8_t> &data)
{
    size_t pos = 0;

    JobAssignment job{};

    job.job_id = read_string(data, pos);

    uint32_t type = read_u32(data, pos);
    uint32_t priority = read_u32(data, pos);

    if (type > static_cast<uint32_t>(JobType::AUTOMATED_TESTING))
        throw runtime_error("Invalid job type");

    if (priority > static_cast<uint32_t>(JobPriority::HIGH))
        throw runtime_error("Invalid job priority");

    job.job_type = static_cast<JobType>(type);
    job.priority = static_cast<JobPriority>(priority);

    job.max_attempts = static_cast<int>(read_u32(data, pos));
    job.attempt_count = static_cast<int>(read_u32(data, pos));

    if (job.max_attempts <= 0 ||
        job.attempt_count < 0 ||
        job.attempt_count > job.max_attempts)
    {
        throw runtime_error("Invalid job attempt information");
    }

    // Deserialize payload according to the job type.
    switch (job.job_type)
    {
        case JobType::SUM_RANGE:
        {
            SumPayload payload;

            payload.start = read_i64(data, pos);
            payload.end = read_i64(data, pos);

            if (payload.start > payload.end)
                throw runtime_error("Invalid SUM_RANGE payload");

            job.payload = payload;

            break;
        }

        case JobType::PYTHON_SCRIPT:
        {
            PythonPayload payload;

            payload.script_path = read_string(data, pos);
            payload.arguments = read_string_vector(data, pos);

            job.payload = payload;

            break;
        }

        case JobType::ML_TRAINING:
        {
            MLTrainingPayload payload;

            payload.script_path = read_string(data, pos);
            payload.dataset_path = read_string(data, pos);
            payload.model_output_path = read_string(data, pos);
            payload.parameters = read_string_vector(data, pos);

            job.payload = payload;

            break;
        }

        case JobType::ML_INFERENCE:
        {
            MLInferencePayload payload;

            payload.script_path = read_string(data, pos);
            payload.model_path = read_string(data, pos);
            payload.input_path = read_string(data, pos);

            job.payload = payload;

            break;
        }

        case JobType::DATA_PROCESSING:
        {
            DataProcessingPayload payload;

            payload.script_path = read_string(data, pos);
            payload.input_path = read_string(data, pos);
            payload.output_path = read_string(data, pos);

            job.payload = payload;

            break;
        }

        case JobType::NATIVE_EXECUTABLE:
        {
            NativeExecutablePayload payload;

            payload.executable_path = read_string(data, pos);
            payload.arguments = read_string_vector(data, pos);

            job.payload = payload;

            break;
        }

        case JobType::CODE_COMPILATION:
        {
            CompilationPayload payload;

            payload.source_path = read_string(data, pos);
            payload.output_path = read_string(data, pos);
            payload.compiler = read_string(data, pos);

            job.payload = payload;

            break;
        }

        case JobType::AUTOMATED_TESTING:
        {
            TestingPayload payload;

            payload.test_command = read_string(data, pos);
            payload.working_directory = read_string(data, pos);

            job.payload = payload;

            break;
        }
    }

    ensure_consumed(data, pos);

    if (job.job_id.empty())
        throw runtime_error("Invalid job assignment ID");

    return job;
}

// =============================================
// JOB RESULT SERIALIZATION
// =============================================

vector<uint8_t> serialize_job_result(const JobResult &result)
{
    vector<uint8_t> data;

    // Job ID
    append_string(data, result.job_id);

    const JobExecutionResult &r = result.result;

    // Exit code
    append_i64(data, r.exit_code);

    // Standard output and error
    append_string(data, r.output);
    append_string(data, r.standard_error);
    append_string(data, r.error);

    // Optional numeric result
    append_u32(data, r.numeric_result.has_value() ? 1 : 0);

    if (r.numeric_result.has_value())
        append_i64(data, r.numeric_result.value());

    // Generated output files
    append_string_vector(data, r.output_files);

    if (data.size() > MAX_PAYLOAD_SIZE)
        throw invalid_argument("Job result exceeds maximum payload size");

    return data;
}


JobResult deserialize_job_result(const vector<uint8_t> &data)
{
    size_t pos = 0;

    JobResult result{};

    // Job ID
    result.job_id = read_string(data, pos);

    // Exit code
    long long exit_code = read_i64(data, pos);

    if (exit_code < numeric_limits<int>::min() ||
        exit_code > numeric_limits<int>::max())
    {
        throw runtime_error("Invalid job exit code");
    }

    result.result.exit_code = static_cast<int>(exit_code);

    // Standard output and error
    result.result.output = read_string(data, pos);
    result.result.standard_error = read_string(data, pos);
    result.result.error = read_string(data, pos);

    // Optional numeric result
    uint32_t has_numeric_result = read_u32(data, pos);

    if (has_numeric_result > 1)
        throw runtime_error("Invalid numeric result flag");

    if (has_numeric_result == 1)
        result.result.numeric_result = read_i64(data, pos);

    // Generated output files
    result.result.output_files = read_string_vector(data, pos);

    ensure_consumed(data, pos);

    if (result.job_id.empty())
        throw runtime_error("Invalid job result ID");

    return result;
}
