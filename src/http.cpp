#include "http.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

static std::string shell_escape(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

HttpResult http_get(const std::string& url, long timeout_sec) {
    HttpResult r;

    char tmpl[] = "/tmp/m3u_player_http_XXXXXX";
    int fd = mkstemp(tmpl);
    if (fd < 0) { r.error = "mkstemp failed"; return r; }
    close(fd);
    const std::string body_path = tmpl;

    std::string cmd =
        "curl -sSL --max-time " + std::to_string(timeout_sec) + " "
        "-A 'VLC/3.0.20 LibVLC/3.0.20' "
        "-o " + shell_escape(body_path) + " "
        "-w '%{http_code}' " +
        shell_escape(url);

    FILE* p = popen(cmd.c_str(), "r");
    if (!p) {
        r.error = "popen failed";
        std::remove(body_path.c_str());
        return r;
    }
    std::string code;
    char buf[64];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) code.append(buf, n);
    int rc = pclose(p);

    if (!code.empty()) {
        try { r.http_code = std::stoi(code); } catch (...) {}
    }

    {
        std::ifstream f(body_path, std::ios::binary);
        std::stringstream ss; ss << f.rdbuf();
        r.body = ss.str();
    }
    std::remove(body_path.c_str());

    if (rc != 0 && r.body.empty()) r.error = "curl exit " + std::to_string(rc);
    else if (r.http_code != 0 && r.http_code != 200 && r.body.empty())
        r.error = "HTTP " + std::to_string(r.http_code);

    return r;
}
