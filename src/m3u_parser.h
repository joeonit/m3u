#pragma once

#include <string>
#include <vector>

enum class StreamKind { Live, VOD, Unknown };

struct M3UEntry {
    std::string name;
    std::string url;
    std::string group;
    std::string logo;
    std::string tvg_id;
    StreamKind kind = StreamKind::Unknown;
};

std::vector<M3UEntry> parse_m3u(const std::string& content);
