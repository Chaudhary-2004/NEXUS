#ifndef PROTOCOL_H
#define PROTOCOL_H
#include "core/job.h"
#include "core/job_result.h"
#include <string>
#include <cstdint>
#include <vector>

enum class MessageType : uint16_t
{
    REGISTER = 1,
    REGISTER_ACK = 2,
    JOB_ASSIGN = 3,
    JOB_RESULT = 4,
    HEARTBEAT = 5,
    SHUTDOWN = 6,
    ERROR = 7
};

struct MessageHeader
{
    uint16_t version;
    uint16_t message_type;
    uint32_t payload_size;
};

constexpr uint16_t PROTOCOL_VERSION = 1;
constexpr uint32_t MAX_PAYLOAD_SIZE = 1024 * 1024;

struct NetworkMessage
{
    MessageType type;
    std::vector<uint8_t> payload;
};

void send_message(int socket_fd, MessageType type,
                  const std::vector<uint8_t>& payload);

NetworkMessage receive_message(int socket_fd);


struct WorkerRegistration
{
    std::string worker_id;
};

struct JobAssignment
{
    std::string job_id;
    JobType job_type;
    JobPriority priority;
    JobPayload payload;
    int max_attempts;
    int attempt_count;
};
struct JobResult
{
    std::string job_id;
    JobExecutionResult result;
};


// Worker registration serialization
std::vector<uint8_t> serialize_registration(
    const WorkerRegistration& registration);

WorkerRegistration deserialize_registration(
    const std::vector<uint8_t>& data);

// Job assignment serialization
std::vector<uint8_t> serialize_job_assignment(
    const JobAssignment& job);

JobAssignment deserialize_job_assignment(
    const std::vector<uint8_t>& data);

// Job result serialization
std::vector<uint8_t> serialize_job_result(
    const JobResult& result);

JobResult deserialize_job_result(
    const std::vector<uint8_t>& data);
#endif