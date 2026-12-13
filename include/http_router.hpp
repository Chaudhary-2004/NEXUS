
#ifndef HTTP_ROUTER_HPP
#define HTTP_ROUTER_HPP

#include "http_parser.hpp"

#include <string>
#include <map>
#include <functional>
#include <vector>

struct HttpResponse
{
    int status = 200;
    std::string status_text = "OK";
    std::string content_type = "application/json";
    std::string body;
};

class HttpRouter
{
public:

    using Handler =
        std::function<HttpResponse(const HttpRequest&)>;

    using Params = std::map<std::string, std::string>;

    using ParamHandler =
        std::function<HttpResponse(const HttpRequest&, const Params&)>;

    void add_route(
        const std::string& method,
        const std::string& path,
        Handler handler
    );

    void add_param_route(
        const std::string& method,
        const std::string& path,
        ParamHandler handler
    );

    HttpResponse dispatch(const HttpRequest& request) const;

private:

    struct ParamRoute
    {
        std::string method;
        std::string path;
        ParamHandler handler;
    };

    std::map<std::pair<std::string, std::string>, Handler> routes;

    std::vector<ParamRoute> param_routes;
};

#endif
