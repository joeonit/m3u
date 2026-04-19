#include "m3u_parser.h"

#include <algorithm>
#include <cctype>
#include <sstream>

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    size_t b = s.find_last_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, b - a + 1);
}

static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

static std::string extract_attr(const std::string& line, const std::string& key) {
    const std::string needle = key + "=\"";
    size_t p = line.find(needle);
    if (p == std::string::npos) return {};
    p += needle.size();
    size_t end = line.find('"', p);
    if (end == std::string::npos) return {};
    return line.substr(p, end - p);
}

static StreamKind guess_kind(const std::string& url, const std::string& group) {
    const std::string u = lower(url);
    const std::string g = lower(group);

    if (u.find(".m3u8") != std::string::npos) return StreamKind::Live;
    if (u.find(".ts") != std::string::npos) return StreamKind::Live;

    if (u.find("/movie/") != std::string::npos) return StreamKind::VOD;
    if (u.find("/series/") != std::string::npos) return StreamKind::VOD;
    if (u.find(".mp4") != std::string::npos) return StreamKind::VOD;
    if (u.find(".mkv") != std::string::npos) return StreamKind::VOD;
    if (u.find(".avi") != std::string::npos) return StreamKind::VOD;
    if (u.find(".mov") != std::string::npos) return StreamKind::VOD;

    if (g.find("vod") != std::string::npos) return StreamKind::VOD;
    if (g.find("movie") != std::string::npos) return StreamKind::VOD;
    if (g.find("series") != std::string::npos) return StreamKind::VOD;
    if (g.find("film") != std::string::npos) return StreamKind::VOD;

    return StreamKind::Live;
}

static void strip_bom(std::string& s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
}

std::vector<M3UEntry> parse_m3u(const std::string& content_in) {
    std::string content = content_in;
    strip_bom(content);

    std::vector<M3UEntry> out;
    std::istringstream ss(content);
    std::string line;
    M3UEntry pending;
    bool has_pending = false;

    while (std::getline(ss, line)) {
        line = trim(line);
        if (line.empty()) continue;

        if (line.rfind("#EXTM3U", 0) == 0) continue;

        if (line.rfind("#EXTINF:", 0) == 0) {
            pending = {};
            pending.group  = extract_attr(line, "group-title");
            pending.logo   = extract_attr(line, "tvg-logo");
            pending.tvg_id = extract_attr(line, "tvg-id");
            size_t comma = line.rfind(',');
            if (comma != std::string::npos) {
                pending.name = trim(line.substr(comma + 1));
            }
            has_pending = true;
            continue;
        }

        if (line[0] == '#') continue;

        if (has_pending) {
            pending.url  = line;
            pending.kind = guess_kind(pending.url, pending.group);
            if (pending.name.empty()) pending.name = line;
            out.push_back(pending);
            has_pending = false;
        } else {
            M3UEntry e;
            e.url  = line;
            e.name = line;
            e.kind = guess_kind(line, {});
            out.push_back(e);
        }
    }
    return out;
}
