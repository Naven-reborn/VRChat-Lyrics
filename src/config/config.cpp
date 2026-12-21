#include "config.h"

#include <Windows.h>
#include <ShlObj.h>
#include <filesystem>
#include <fstream>
#include <string>

#include "json.hpp"

#pragma comment(lib, "Shell32.lib")

namespace config {

std::filesystem::path DataDir() {
    PWSTR appdata = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata))) {
        return std::filesystem::current_path();
    }
    std::filesystem::path p = appdata;
    CoTaskMemFree(appdata);
#ifdef VRC_UI_TEST
    return p / L"vrc-lyrics-ui-test";
#else
    return p / L"vrc-lyrics";
#endif
}

static std::filesystem::path ConfigPath() {
    return DataDir() / L"config.json";
}

void Load(menu::State& s) {
    auto path = ConfigPath();
    std::ifstream f(path);
    if (!f.is_open()) return;
    nlohmann::json j;
    try { f >> j; } catch (...) { return; }

    auto get_str = [&](const char* k, char* dst, size_t cap) {
        if (!j.contains(k) || !j[k].is_string()) return;
        std::string v = j[k].get<std::string>();
        size_t n = v.size() < cap - 1 ? v.size() : cap - 1;
        std::memcpy(dst, v.data(), n);
        dst[n] = 0;
    };
    auto get_int = [&](const char* k, int& dst) {
        if (j.contains(k) && j[k].is_number_integer()) dst = j[k].get<int>();
    };
    auto get_bool = [&](const char* k, bool& dst) {
        if (j.contains(k) && j[k].is_boolean()) dst = j[k].get<bool>();
    };
    auto get_float = [&](const char* k, float& dst) {
        if (j.contains(k) && j[k].is_number()) dst = j[k].get<float>();
    };

    int lang = (int)s.language;
    get_int("language", lang);
    s.language = (i18n::Lang)lang;
    int th = (int)s.theme;
    get_int("theme", th);
    // 0=Dark 1=Light 2=Blur;越界回 Dark,避免脏 config 把 UI 弄崩。
    if (th < 0 || th > 2) th = 0;
    s.theme = (menu::Theme)th;
    get_int("blur_opacity", s.blur_opacity);
    if (s.blur_opacity < 0) s.blur_opacity = 0;
    if (s.blur_opacity > 100) s.blur_opacity = 100;
    get_bool("send_while_paused",  s.send_while_paused);
    get_bool("lyric_motion", s.lyric_motion);
    get_bool("ui_motion", s.ui_motion);
    get_bool("show_foreground_app",s.show_foreground_app);
    get_bool("minimize_to_tray",   s.minimize_to_tray);
    get_str ("osc_host",           s.osc_host, sizeof(s.osc_host));
    get_int ("osc_port",           s.osc_port);
    get_int ("rate_limit_ms",      s.rate_limit_ms);
    get_int ("lyrics_provider",    s.lyrics_provider);
    get_bool("include_translation",s.include_translation);
    get_bool("avatar_lyrics",      s.avatar_lyrics);
    get_int ("avatar_packet_ms",   s.avatar_packet_ms);
    get_int ("avatar_lead_ms",     s.avatar_lead_ms);
    get_bool("avatar_v4",          s.avatar_v4);
    get_bool("strip_metadata_tags",s.strip_metadata_tags);
    get_str ("fmt_lyrics",         s.fmt_lyrics,    sizeof(s.fmt_lyrics));
    get_str ("fmt_no_lyrics",      s.fmt_no_lyrics, sizeof(s.fmt_no_lyrics));
    get_str ("fmt_paused",         s.fmt_paused,    sizeof(s.fmt_paused));

    // v3.3 format builder
    auto load_builder = [&](const char* key, menu::State::FmtBuilder& b) {
        if (!j.contains(key) || !j[key].is_object()) return;
        const auto& o = j[key];
        if (o.contains("layout") && o["layout"].is_number_integer())
            b.layout = o["layout"].get<int>();
        if (o.contains("sep") && o["sep"].is_number_integer())
            b.sep_style = o["sep"].get<int>();
        if (o.contains("order") && o["order"].is_array()) {
            int n = 0;
            for (auto& v : o["order"]) {
                if (n >= menu::State::kFmtOrderCap - 1) break;
                if (v.is_number_integer()) {
                    int id = v.get<int>();
                    if (id >= 0 && id < menu::State::kFmtFieldCount)
                        b.order[n++] = (unsigned char)id;
                }
            }
            for (int i = n; i < menu::State::kFmtOrderCap; ++i) b.order[i] = 0xFF;
        }
        if (o.contains("enabled") && o["enabled"].is_array()) {
            int i = 0;
            for (auto& v : o["enabled"]) {
                if (i >= menu::State::kFmtFieldCount) break;
                if (v.is_boolean()) b.enabled[i] = v.get<bool>();
                ++i;
            }
        }
    };
    load_builder("fmt_builder_lyrics", s.fmt_with_lyrics);
    load_builder("fmt_builder_no_lyrics", s.fmt_without_lyrics);
    // 旧字符串 → builder(仅默认 builder 时)
    menu::MigrateLegacyFormats(s);

    get_str  ("audio_target_device_id", s.audio_target_device_id, sizeof(s.audio_target_device_id));
    get_float("audio_gain_db",          s.audio_gain_db);
    get_bool ("audio_limiter",          s.audio_limiter);
    get_bool ("audio_autostart",        s.audio_autostart);

    // Activity tab (v3.1)
    get_bool ("afk_auto",          s.afk_auto);
    get_int  ("afk_threshold_min", s.afk_threshold_min);
    get_str  ("emoji_game",    s.emoji_game,    sizeof(s.emoji_game));
    get_str  ("emoji_browser", s.emoji_browser, sizeof(s.emoji_browser));
    get_str  ("emoji_chat",    s.emoji_chat,    sizeof(s.emoji_chat));
    get_str  ("emoji_dev",     s.emoji_dev,     sizeof(s.emoji_dev));
    get_str  ("emoji_music",   s.emoji_music,   sizeof(s.emoji_music));
    get_str  ("emoji_office",  s.emoji_office,  sizeof(s.emoji_office));
    get_str  ("emoji_stream",  s.emoji_stream,  sizeof(s.emoji_stream));
}

bool Save(const menu::State& s) {
    auto dir = DataDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    nlohmann::json j;
    j["language"]           = (int)s.language;
    j["theme"]              = (int)s.theme;
    j["blur_opacity"]       = s.blur_opacity;
    j["send_while_paused"]  = s.send_while_paused;
    j["lyric_motion"] = s.lyric_motion;
    j["ui_motion"] = s.ui_motion;
    j["show_foreground_app"]= s.show_foreground_app;
    j["minimize_to_tray"]   = s.minimize_to_tray;
    j["osc_host"]           = s.osc_host;
    j["osc_port"]           = s.osc_port;
    j["rate_limit_ms"]      = s.rate_limit_ms;
    j["lyrics_provider"]    = s.lyrics_provider;
    j["include_translation"]= s.include_translation;
    j["avatar_lyrics"]      = s.avatar_lyrics;
    j["avatar_packet_ms"]   = s.avatar_packet_ms;
    j["avatar_lead_ms"]     = s.avatar_lead_ms;
    j["avatar_v4"]          = s.avatar_v4;
    j["strip_metadata_tags"]= s.strip_metadata_tags;
    // 旧字符串字段仍写出,方便回滚旧版;真正生效的是 builder。
    j["fmt_lyrics"]         = s.fmt_lyrics;
    j["fmt_no_lyrics"]      = s.fmt_no_lyrics;
    j["fmt_paused"]         = s.fmt_paused;

    auto save_builder = [](const menu::State::FmtBuilder& b) {
        nlohmann::json o;
        o["layout"] = b.layout;
        o["sep"]    = b.sep_style;
        nlohmann::json order = nlohmann::json::array();
        for (int i = 0; i < menu::State::kFmtOrderCap; ++i) {
            if (b.order[i] == 0xFF) break;
            order.push_back((int)b.order[i]);
        }
        o["order"] = order;
        nlohmann::json en = nlohmann::json::array();
        for (int i = 0; i < menu::State::kFmtFieldCount; ++i)
            en.push_back(b.enabled[i]);
        o["enabled"] = en;
        return o;
    };
    j["fmt_builder_lyrics"]    = save_builder(s.fmt_with_lyrics);
    j["fmt_builder_no_lyrics"] = save_builder(s.fmt_without_lyrics);

    j["audio_target_device_id"] = s.audio_target_device_id;
    j["audio_gain_db"]          = s.audio_gain_db;
    j["audio_limiter"]          = s.audio_limiter;
    j["audio_autostart"]        = s.audio_autostart;

    j["afk_auto"]               = s.afk_auto;
    j["afk_threshold_min"]      = s.afk_threshold_min;
    j["emoji_game"]             = s.emoji_game;
    j["emoji_browser"]          = s.emoji_browser;
    j["emoji_chat"]             = s.emoji_chat;
    j["emoji_dev"]              = s.emoji_dev;
    j["emoji_music"]            = s.emoji_music;
    j["emoji_office"]           = s.emoji_office;
    j["emoji_stream"]           = s.emoji_stream;

    auto tmp = ConfigPath();
    tmp += L".tmp";
    {
        std::ofstream out(tmp);
        if (!out.is_open()) return false;
        out << j.dump(2);
    }
    std::filesystem::rename(tmp, ConfigPath(), ec);
    return !ec;
}

}
