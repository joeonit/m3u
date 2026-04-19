#include "xtream.h"

#include "http.h"

#include <nlohmann/json.hpp>

#include <cctype>
#include <string>
#include <unordered_map>

using json = nlohmann::json;

static std::string url_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hex = s.substr(i + 1, 2);
            try { out += (char)std::stoi(hex, nullptr, 16); i += 2; continue; }
            catch (...) {}
        }
        if (s[i] == '+') out += ' ';
        else out += s[i];
    }
    return out;
}

static std::unordered_map<std::string, std::string> parse_query(const std::string& q) {
    std::unordered_map<std::string, std::string> out;
    size_t i = 0;
    while (i < q.size()) {
        size_t amp = q.find('&', i);
        if (amp == std::string::npos) amp = q.size();
        size_t eq = q.find('=', i);
        if (eq != std::string::npos && eq < amp) {
            out[url_decode(q.substr(i, eq - i))] = url_decode(q.substr(eq + 1, amp - eq - 1));
        }
        i = amp + 1;
    }
    return out;
}

bool parse_xtream_url(const std::string& url, XtreamCreds& out) {
    std::string u = url;
    // scheme
    size_t scheme_end = u.find("://");
    if (scheme_end == std::string::npos) return false;
    out.scheme = u.substr(0, scheme_end);
    if (out.scheme != "http" && out.scheme != "https") return false;
    size_t rest = scheme_end + 3;
    // host
    size_t path_start = u.find('/', rest);
    if (path_start == std::string::npos) return false;
    out.host = u.substr(rest, path_start - rest);
    // path + query
    std::string pq = u.substr(path_start);
    size_t qpos = pq.find('?');
    std::string path = qpos == std::string::npos ? pq : pq.substr(0, qpos);
    std::string query = qpos == std::string::npos ? std::string{} : pq.substr(qpos + 1);

    const bool path_ok =
        path.find("get.php") != std::string::npos ||
        path.find("player_api.php") != std::string::npos;
    if (!path_ok) return false;

    auto params = parse_query(query);
    auto it_u = params.find("username");
    auto it_p = params.find("password");
    if (it_u == params.end() || it_p == params.end()) return false;
    out.username = it_u->second;
    out.password = it_p->second;
    return !out.username.empty() && !out.password.empty();
}

static std::string get_str(const json& j, const char* key, const std::string& fallback = {}) {
    if (!j.contains(key) || j[key].is_null()) return fallback;
    if (j[key].is_string()) return j[key].get<std::string>();
    if (j[key].is_number_integer()) return std::to_string(j[key].get<long long>());
    if (j[key].is_number_unsigned()) return std::to_string(j[key].get<unsigned long long>());
    if (j[key].is_number_float()) return std::to_string(j[key].get<double>());
    return fallback;
}

static std::string api_url(const XtreamCreds& c, const std::string& action) {
    std::string u = c.scheme + "://" + c.host + "/player_api.php"
                    "?username=" + c.username +
                    "&password=" + c.password;
    if (!action.empty()) u += "&action=" + action;
    return u;
}

XtreamFetchResult xtream_fetch(const XtreamCreds& creds) {
    XtreamFetchResult r;

    // Stream media usually served over http on default port for Xtream panels.
    const std::string stream_base = "http://" + creds.host;

    auto fetch_json = [&](const std::string& action, json& out) -> std::string {
        HttpResult h = http_get(api_url(creds, action), 90);
        if (!h.error.empty()) return "API " + action + ": " + h.error;
        if (h.http_code != 200) {
            return "API " + action + ": HTTP " + std::to_string(h.http_code);
        }
        try { out = json::parse(h.body); }
        catch (const std::exception& e) { return std::string("API ") + action + ": bad JSON: " + e.what(); }
        return {};
    };

    json live_cats, live_streams, vod_cats, vod_streams;

    if (auto e = fetch_json("get_live_categories", live_cats); !e.empty()) r.error = e;
    if (r.error.empty()) if (auto e = fetch_json("get_live_streams", live_streams); !e.empty()) r.error = e;
    if (r.error.empty()) if (auto e = fetch_json("get_vod_categories", vod_cats); !e.empty()) r.error = e;
    if (r.error.empty()) if (auto e = fetch_json("get_vod_streams", vod_streams); !e.empty()) r.error = e;
    if (!r.error.empty()) return r;

    std::unordered_map<std::string, std::string> live_cat_map, vod_cat_map;
    if (live_cats.is_array())
        for (auto& c : live_cats)
            live_cat_map[get_str(c, "category_id")] = get_str(c, "category_name");
    if (vod_cats.is_array())
        for (auto& c : vod_cats)
            vod_cat_map[get_str(c, "category_id")] = get_str(c, "category_name");

    if (live_streams.is_array()) {
        for (auto& s : live_streams) {
            M3UEntry e;
            e.name   = get_str(s, "name");
            e.logo   = get_str(s, "stream_icon");
            e.tvg_id = get_str(s, "epg_channel_id");
            std::string cid = get_str(s, "category_id");
            e.group = live_cat_map.count(cid) ? live_cat_map[cid] : std::string{};
            std::string id = get_str(s, "stream_id");
            e.url = stream_base + "/live/" + creds.username + "/" + creds.password + "/" + id + ".ts";
            e.kind = StreamKind::Live;
            r.entries.push_back(std::move(e));
            r.live_count++;
        }
    }

    if (vod_streams.is_array()) {
        for (auto& s : vod_streams) {
            M3UEntry e;
            e.name   = get_str(s, "name");
            e.logo   = get_str(s, "stream_icon");
            std::string cid = get_str(s, "category_id");
            e.group = vod_cat_map.count(cid) ? vod_cat_map[cid] : std::string{};
            std::string id  = get_str(s, "stream_id");
            std::string ext = get_str(s, "container_extension", "mp4");
            e.url = stream_base + "/movie/" + creds.username + "/" + creds.password + "/" + id + "." + ext;
            e.kind = StreamKind::VOD;
            r.entries.push_back(std::move(e));
            r.vod_count++;
        }
    }

    return r;
}
