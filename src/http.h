#pragma once

#include <string>

struct HttpResult {
    std::string body;
    int http_code = 0;
    std::string error;
};

HttpResult http_get(const std::string& url, long timeout_sec = 60);
