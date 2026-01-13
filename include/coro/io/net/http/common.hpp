#pragma once

#include <string_view>
#include <string>

namespace coro::io::net::http
{

enum class http_method
{
    GET,
    POST,
    PUT,
    DELETE,
    HEAD,
    OPTIONS,
    PATCH,
    CONNECT,
    TRACE,
    UNKNOWN
};

enum class http_version
{
    HTTP_1_0,
    HTTP_1_1,
    UNKNOWN
};

enum class http_status
{
    OK = 200,
    CREATED = 201,
    ACCEPTED = 202,
    NO_CONTENT = 204,
    
    MOVED_PERMANENTLY = 301,
    FOUND = 302,
    NOT_MODIFIED = 304,
    
    BAD_REQUEST = 400,
    UNAUTHORIZED = 401,
    FORBIDDEN = 403,
    NOT_FOUND = 404,
    METHOD_NOT_ALLOWED = 405,
    REQUEST_TIMEOUT = 408,
    LENGTH_REQUIRED = 411,
    PAYLOAD_TOO_LARGE = 413,
    
    INTERNAL_SERVER_ERROR = 500,
    NOT_IMPLEMENTED = 501,
    BAD_GATEWAY = 502,
    SERVICE_UNAVAILABLE = 503,
    GATEWAY_TIMEOUT = 504
};

inline std::string_view to_string(http_method method)
{
    switch (method)
    {
        case http_method::GET: return "GET";
        case http_method::POST: return "POST";
        case http_method::PUT: return "PUT";
        case http_method::DELETE: return "DELETE";
        case http_method::HEAD: return "HEAD";
        case http_method::OPTIONS: return "OPTIONS";
        case http_method::PATCH: return "PATCH";
        case http_method::CONNECT: return "CONNECT";
        case http_method::TRACE: return "TRACE";
        default: return "UNKNOWN";
    }
}

inline std::string_view to_string(http_version version)
{
    switch (version)
    {
        case http_version::HTTP_1_0: return "HTTP/1.0";
        case http_version::HTTP_1_1: return "HTTP/1.1";
        default: return "HTTP/1.1";
    }
}

inline std::string_view to_string(http_status status)
{
    switch (status)
    {
        case http_status::OK: return "OK";
        case http_status::CREATED: return "Created";
        case http_status::ACCEPTED: return "Accepted";
        case http_status::NO_CONTENT: return "No Content";
        case http_status::MOVED_PERMANENTLY: return "Moved Permanently";
        case http_status::FOUND: return "Found";
        case http_status::NOT_MODIFIED: return "Not Modified";
        case http_status::BAD_REQUEST: return "Bad Request";
        case http_status::UNAUTHORIZED: return "Unauthorized";
        case http_status::FORBIDDEN: return "Forbidden";
        case http_status::NOT_FOUND: return "Not Found";
        case http_status::METHOD_NOT_ALLOWED: return "Method Not Allowed";
        case http_status::REQUEST_TIMEOUT: return "Request Timeout";
        case http_status::LENGTH_REQUIRED: return "Length Required";
        case http_status::PAYLOAD_TOO_LARGE: return "Payload Too Large";
        case http_status::INTERNAL_SERVER_ERROR: return "Internal Server Error";
        case http_status::NOT_IMPLEMENTED: return "Not Implemented";
        case http_status::BAD_GATEWAY: return "Bad Gateway";
        case http_status::SERVICE_UNAVAILABLE: return "Service Unavailable";
        case http_status::GATEWAY_TIMEOUT: return "Gateway Timeout";
        default: return "Unknown";
    }
}

} // namespace coro::io::net::http

