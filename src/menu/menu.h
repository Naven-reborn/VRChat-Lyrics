#pragma once
#include "style.h"
#include "i18n/i18n.h"
#include "bilibili/parser.h"
#include <cstdint>
#include <string>

namespace menu {

enum class Tab { Lyrics = 0, Activity = 1, Audio = 2, Video = 3, Settings = 4 };

struct State {
    Tab current_tab = Tab::Lyrics;
    Tab last_tab    = Tab::Lyrics;
    float tab_transition = 1.f;

    i18n::Lang language = i18n::Lang::EN;
    Theme      theme    = Theme::Dark;
    // Blur opacity 0..100. 0=more glass, 100=more solid. Default 55. Persisted.
    int        blur_opacity = 55;


    // Home tab (placeholder bindings — will move to AppState later)
    bool service_running = false;
    bool send_while_paused = true;
    bool show_foreground_app = true;       // append "🎮 AppName" to chatbox
    char foreground_app[64] = "";          // updated by main.cpp each frame
    int  foreground_category = 0;          // util::AppCategory enum value
    uint32_t idle_seconds = 0;             // GetLastInputInfo, updated each frame

    // Status override — session-only (会话级,不写 config)。优先级最高,顶掉
    // AFK 和前台应用,直到 _remaining_sec 走到 0 或用户清空。
    char status_override[96]       = "";
    char status_override_emoji[8]  = "";   // UTF-8,如 "\xF0\x9F\x92\xA4"
    int  status_override_clear_min = 0;    // 0=永久 / 5 / 30 / 60
    int  status_override_remaining_sec = 0; // 倒计时,0 且 clear_min>0 时清空

    // AFK 自动:键鼠空闲超过 threshold 分钟,chatbox 前缀显示 "💤 AFK"。
    bool afk_auto = true;                  // 持久化
    int  afk_threshold_min = 5;            // 持久化

    // 分类前缀图标,每类一个 UTF-8 emoji(用户可在 UI 里从 4 个候选改)。持久化。
    char emoji_game[8]    = "\xF0\x9F\x8E\xAE"; // 🎮
    char emoji_browser[8] = "\xF0\x9F\x8C\x90"; // 🌐
    char emoji_chat[8]    = "\xF0\x9F\x92\xAC"; // 💬
    char emoji_dev[8]     = "\xF0\x9F\x92\xBB"; // 💻
    char emoji_music[8]   = "\xF0\x9F\x8E\xB5"; // 🎵
    char emoji_office[8]  = "\xF0\x9F\x93\x84"; // 📄
    char emoji_stream[8]  = "\xF0\x9F\x8E\xAC"; // 🎬

    // Live playback view — pushed in each frame from main.cpp.
    bool        np_detected   = false;
    bool        np_playing    = false;
    char        np_title[256] = "not detected";
    char        np_artist[256]= "";
    char        np_album[256] = "";
    char        np_ncm_id[64] = "";
    int         np_pos_ms     = 0;
    int         np_dur_ms     = 0;
    bool        np_has_lyrics = false;
    char        np_current_line[512] = "";
    std::string np_track_key;
    bool lyric_motion = true;
    bool ui_motion = true;
    bool scroll_to_format = false;
    void* cover_square_srv = nullptr;
    // 音乐源:0=Other 1=NetEase 2=Spotify 3=YTMusic,跟 playback::Source 一一对应。
    // main.cpp 每帧推,NOW PLAYING 卡里显示成 "NetEase Cloud" / "Spotify" / ...
    int         np_source = 0;

    // Album cover. main.cpp owns the ID3D11ShaderResourceView's lifetime.
    void* cover_srv = nullptr;
    void* cover_srv_prev = nullptr; // for fade-out during song change
    float cover_angle = 0.f;        // radians, accumulated
    float cover_swap_anim = 1.f;    // 0 = just swapped (crossfade in), 1 = settled

    // Save toolbar wiring. menu.cpp sets save_request=true on click; main.cpp
    // sees it, calls config::Save, then resets to false and bumps save_toast.
    bool  save_request   = false;
    float save_toast_sec = 0.f;     // counts down to 0; > 0 means show "Saved"

    // Settings tab
    char osc_host[64] = "127.0.0.1";
    int  osc_port = 9000;
    int  rate_limit_ms = 1300;
    int  lyrics_provider = 0; // 0=Netease only, 1=Netease then LRCLib, 2=LRCLib only
    bool include_translation = false;
    // 模型歌词:把歌词通过 OSC 头像参数发给模型上的歌词特效(如 World Lyrics)。
    // 有翻译的歌 = 胸口原文 + 脚下翻译;没翻译的 = 上一句 / 当前句 / 下一句。
    bool avatar_lyrics = false;
    int  avatar_packet_ms = 150;   // 每个字之间的间隔(要 ≥ VRChat 参数同步间隔,别人才收得全)
    int  avatar_lead_ms = 0;       // 时间微调:正数 = 提前出现
    bool avatar_v4 = true;         // 快速协议:每包 5 个字;关掉 = 旧版协议(每包 1 个字)
    char avatar_status[160] = "";  // main.cpp 每帧写入,设置页显示
    bool strip_metadata_tags = true;
    // 关窗时最小化到托盘后台跑(默认开)。关掉则真正退出进程。
    bool minimize_to_tray = true;

    // ---- Chatbox 格式构建器(v3.3) ----
    // 不再让用户手敲模板字符串:用「字段顺序 + 开关」拼出最终文案。
    // 兼容旧 config 的 fmt_lyrics/fmt_no_lyrics/fmt_paused 字符串(启动时迁移一次)。
    //
    // 字段 id(存在 order[] 里):
    //   0=status  1=icon  2=title  3=artist  4=progress  5=lyrics
    // order 里 0xFF 结尾;最多 6 个字段。
    // layout: 0=单行  1=两行(歌词/进度换行,前面用空格拼,后面单独一行)
    // sep_style: 0=" - "  1=" · "  2=" | "  3=" "
    static constexpr int kFmtFieldCount = 6;
    static constexpr int kFmtOrderCap   = 8; // 6 fields + sentinel room
    struct FmtBuilder {
        // 字段顺序,值是 field id;0xFF = 结束
        unsigned char order[kFmtOrderCap] = {
            0, 1, 2, 3, 5, 0xFF, 0xFF, 0xFF
        };
        // 各字段是否启用(按 field id 索引)
        bool enabled[kFmtFieldCount] = {
            true,  // status
            true,  // icon
            true,  // title
            true,  // artist
            false, // progress (默认有歌词时不显示进度)
            true,  // lyrics
        };
        int  layout    = 1; // 0=one-line 1=two-line
        int  sep_style = 0; // 0=" - " 1=" · " 2=" | " 3=" "
    };
    // 两种场景各一份构建器
    FmtBuilder fmt_with_lyrics;   // 有歌词(播放/暂停都用,暂停时 icon 会变 ⏸)
    FmtBuilder fmt_without_lyrics; // 无歌词 / 前奏
    // 旧版字符串模板(仅兼容读取/迁移;新 UI 不再编辑它们)
    char fmt_lyrics[256]    = "{status} {name} - {artist}\n{mic} {lyrics}";
    char fmt_no_lyrics[256] = "{status} {name} - {artist}";
    char fmt_paused[256]    = "{status} {name} - {artist}";

    // Audio relay tab — most fields are runtime-only; only the four marked
    // (*) are persisted by config.cpp.
    bool  audio_vbcable_installed = false;
    bool  audio_netease_detected  = false;
    bool  audio_relay_running     = false;
    char  audio_target_device_id[256] = "";   // (*) UTF-8 of wide endpoint id
    char  audio_target_device_label[128] = "";
    float audio_gain_db = -3.f;               // (*) -3 dB default — hotter signal helps Opus SNR through VRChat's voice codec
    bool  audio_limiter = true;               // (*) on by default — last-line brick wall, not a compressor
    bool  audio_autostart = false;            // (*)
    char  audio_status_text[128] = "";
    float audio_peak_dbfs = -120.f;
    bool  audio_install_request = false;
    bool  audio_start_request   = false;
    bool  audio_stop_request    = false;
    bool  audio_refresh_request = false;
    int   audio_install_step    = -1;  // matches audio::InstallStep
    float audio_install_fraction = 0.f;
    char  audio_install_msg[128] = "";

    // Render device list populated by main.cpp every ~2s. Decoupled from
    // audio/devices.h so menu.cpp doesn't pull in COM headers.
    struct AudioDeviceUI {
        char id[256];
        char label[128];
        bool is_vbcable;
        bool is_default;
    };
    AudioDeviceUI audio_devices[16] = {};
    int           audio_device_count = 0;

    // Video parser tab. main.cpp 拉一个 worker 跑 bilibili::Parse,
    // 解析期间 video_status=1,完成后填 video_result_url + video_status=2/3。
    char  video_input[512]      = "";    // 用户输入(BV / URL / b23.tv)
    char  video_result_url[8193]= "";    // signed URL, including query parameters
    char  video_result_title[256]= "";   // 视频标题
    char  video_result_meta[128] = "";   // "1440P · DASH · upos-sz-..."
    char  video_error[128]      = "";    // 失败时的本地化提示
    int   video_status          = 0;     // 0=idle 1=parsing 2=ok 3=error
    bool  video_parse_request   = false;
    bool  video_copy_request    = false;
    bool  video_copy_source_request = false;
    int video_page_index=0, video_quality_index=0, video_stream_index=0;
    bilibili::ParseResult video_result;
    bool video_input_changed=true;
    std::string video_last_input;
    float video_copy_toast_sec  = 0.f;   // 复制成功 toast 倒计时
    int video_clipboard_notice = 0;     // 0=none, 1=pasted, 2=empty, 3=too long
    float video_clipboard_notice_sec = 0.f;

    // Bilibili 账号(扫码登录)。这里只放显示用的资料;Cookie 只在 main.cpp
    // 和加密文件里,不进 State。
    // bili_qr_phase: 0=面板关闭 1=获取二维码 2=等待扫码 3=已扫码待确认 4=已过期 5=出错
    bool      bili_logged_in = false;
    bool      bili_vip = false;
    int       bili_level = 0;
    long long bili_mid = 0;
    char      bili_name[96] = "";
    char      bili_vip_label[48] = "";
    void*     bili_avatar_srv = nullptr;    // main.cpp 持有 SRV 生命周期
    int       bili_qr_phase = 0;
    std::string bili_qr_text;               // 编进二维码的登录链接
    int       bili_qr_seconds_left = 0;
    char      bili_qr_error[160] = "";
    int       bili_notice = 0;              // 0=无 1=登录已过期 2=凭据未能保存到本机
    bool      bili_login_request = false;   // 打开面板 / 刷新二维码
    bool      bili_login_cancel = false;
    bool      bili_logout_request = false;
    float     bili_logout_confirm_sec = 0.f; // 退出登录需要二次确认
    float     bili_login_toast_sec = 0.f;
    bool      bili_reparse_hint = false;    // 登录状态在当前结果之后变了
};

void Draw(State& s, int win_w, int win_h);

// 计算当前应该挂在 chatbox 前面的状态前缀(含 emoji 和分隔符,如 "🎮 VRChat · ")。
// 优先级:status_override > AFK > 前台应用。空串表示不挂任何前缀。
// UI 预览和 main.cpp 构造 chatbox 都调这个,保证两边显示一致。
std::string EffectiveStatusPrefix(const State& s);

// Chatbox 格式构建器:把 FmtBuilder + 当前播放状态渲染成最终气泡文案。
// status_prefix 已经带 " · " 尾巴(或空);playing 决定 icon 用 ▶/⏸。
// has_lyrics_line 决定走 with_lyrics 还是 no_lyrics 那份 builder。
std::string RenderChatbox(
    const State& s,
    const char* status_prefix,
    bool playing,
    bool has_lyrics_line,
    const char* lyrics_line);

// 字段显示名(中英繁)。field_id 0..5。
const char* FmtFieldLabel(int field_id);
// 分隔符字面量。
const char* FmtSepLiteral(int sep_style);

// 从旧模板字符串迁移到 builder(仅当 builder 仍是默认时)。config::Load 后调。
void MigrateLegacyFormats(State& s);

// Custom widgets matching the Neverlose look.
bool NLToggle(const char* label, bool* v);
bool NLSliderInt(const char* label, int* v, int v_min, int v_max);
void NLDivider();

// NL 风格的输入框 / 下拉 / 按钮。圆角和 card 系统一致,focus / hover 都有动画。
// width <= 0 表示占满 ContentRegionAvail。返回值含义同 ImGui::* 同名函数。
bool NLInputText(const char* id, const char* hint,
                 char* buf, size_t buf_size, float width = 0.f);
// 整数输入框(只允许数字)。失焦 / 回车时把文本解析回 *v 并钳到 [v_min, v_max]。
// 编辑中不回写,避免跟输入光标打架。返回 true 表示 *v 变了。
bool NLInputInt(const char* id, const char* hint, int* v,
                int v_min, int v_max, float width = 0.f);
// 多行编辑框。flags 直传 ImGui(主要用 ReadOnly)。
bool NLInputTextMultiline(const char* id, const char* hint,
                          char* buf, size_t buf_size,
                          float width, float height,
                          int imgui_flags = 0);
// 下拉。current 是当前选中索引,items 是字符串数组,count 是数组长度。
// 返回 true 表示用户改了选项。
bool NLCombo(const char* id, int* current, const char* const* items, int count, float width = 0.f);
// 按钮。size.x == 0 → ContentRegionAvail.x;size.y == 0 → 默认 36px。
// accent=true 用 accent 配色(亮蓝/亮黄),false 用 input/hover 配色。
// danger=true 用红色配色,accent 时优先 danger。
bool NLButton(const char* label, float width, float height,
              bool accent, bool danger = false, bool disabled = false);

}
