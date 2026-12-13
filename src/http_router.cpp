
#include "http_router.hpp"

#include <sstream>
#include <utility>

using namespace std;

// Split URL into individual path segments
static vector<string> split_path(const string& path)
{
    vector<string> parts;
    stringstream ss(path);
    string segment;

    while (getline(ss, segment, '/'))
    {
        if (!segment.empty())
            parts.push_back(segment);
    }

    return parts;
}

// Check whether a parameterized route matches
static bool match_route(
    const string& route_path,
    const string& request_path,
    HttpRouter::Params& params
)
{
    vector<string> route_parts = split_path(route_path);
    vector<string> request_parts = split_path(request_path);

    if (route_parts.size() != request_parts.size())
        return false;

    for (size_t i = 0; i < route_parts.size(); i++)
    {
        const string& route_part = route_parts[i];
        const string& request_part = request_parts[i];

        // Variable segment: {id}, {name}, etc.
        if (route_part.size() >= 2 &&
            route_part.front() == '{' &&
            route_part.back() == '}')
        {
            string key = route_part.substr(
                1, route_part.size() - 2);

            params[key] = request_part;
        }
        else if (route_part != request_part)
        {
            return false;
        }
    }

    return true;
}

void HttpRouter::add_route(
    const string& method,
    const string& path,
    Handler handler
)
{
    routes[{method, path}] = move(handler);
}

void HttpRouter::add_param_route(
    const string& method,
    const string& path,
    ParamHandler handler
)
{
    param_routes.push_back({
        method,
        path,
        move(handler)
    });
}

HttpResponse HttpRouter::dispatch(
    const HttpRequest& request
) const
{
    // 1. Check exact routes first
    auto it = routes.find({request.method, request.path});

    if (it != routes.end())
        return it->second(request);

    // 2. Check parameterized routes
    for (const auto& route : param_routes)
    {
        if (route.method != request.method)
            continue;

        Params params;

        if (match_route(route.path, request.path, params))
            return route.handler(request, params);
    }

    // 3. No matching route
    return {
        404,
        "Not Found",
        "application/json",
        R"({"error":"Route not found"})"
    };
}
