#pragma once

#include "m3u_parser.h"

#include <string>
#include <vector>

struct XtreamCreds {
    std::string scheme;    // "http" or "https"
    std::string host;      // e.g. cf.business-cloud-neo.ru
    std::string username;
    std::string password;
};

// Detects a URL that looks like an Xtream Codes panel
// (/get.php or /player_api.php with username+password query params).
// Returns true on match and fills `out`.
bool parse_xtream_url(const std::string& url, XtreamCreds& out);

struct XtreamFetchResult {
    std::vector<M3UEntry> entries;
    std::string error;
    int live_count = 0;
    int vod_count = 0;
};

// Calls /player_api.php for live + vod categories and streams, then
// builds playable entries. Stream URLs are http://host/{live,movie}/user/pass/ID.ext
XtreamFetchResult xtream_fetch(const XtreamCreds& creds);
