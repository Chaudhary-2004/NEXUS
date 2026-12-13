
#include "http_parser.hpp"

#include <sstream>
#include <algorithm>
#include <cctype>

// Remove leading and trailing whitespace
static std::string trim(const std::string& s)
{
    size_t a = s.find_first_not_of(" \t\r\n");

    if (a == std::string::npos)
        return "";

    size_t b = s.find_last_not_of(" \t\r\n");

    return s.substr(a, b - a + 1);
}

// Convert string to lowercase
static std::string to_lower(std::string s)
{
    std::transform(
        s.begin(),
        s.end(),
        s.begin(),
        [](unsigned char c)
        {
            return std::tolower(c);
        }
    );

    return s;
}

// Parse raw HTTP request
bool parse_http_request(
    const std::string& raw_request,
    HttpRequest& request
)
{
    // Find end of HTTP headers
    size_t header_end = raw_request.find("\r\n\r\n");

    if (header_end == std::string::npos)
        return false;

    // Separate headers and body
    std::string header_section = raw_request.substr(0, header_end);

    request.body = raw_request.substr(header_end + 4);

    std::istringstream stream(header_section);

    // Parse request line
    std::string request_line;

    if (!std::getline(stream, request_line))
        return false;

    request_line = trim(request_line);

    std::istringstream line_stream(request_line);

    if (!(line_stream >> request.method
                      >> request.path
                      >> request.version))
        return false;

    // Validate HTTP version
    if (request.version != "HTTP/1.0" &&
        request.version != "HTTP/1.1")
        return false;

    // Parse headers
    std::string line;

    while (std::getline(stream, line))
    {
        line = trim(line);

        if (line.empty())
            continue;

        size_t colon = line.find(':');

        if (colon == std::string::npos)
            return false;

        std::string key = to_lower(trim(line.substr(0, colon)));

        std::string value = trim(line.substr(colon + 1));

        if (key.empty())
            return false;

        request.headers[key] = value;
    }

    return true;
}
