#include "avatar_lyrics.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "ws2_32.lib")

#include "avatar_charmap.inc"
#include "../i18n/i18n.h"

namespace osc {

namespace {

constexpr int kMaxGlyphs = 48;
constexpr int kPtrLenX = 100, kPtrLenY = 101, kPtrRoll = 110, kPtrTrans = 111, kPtrHide = 112, kPtrTransB = 113;
constexpr int kV3PtrX = 1, kV3PtrY = 49;
constexpr int kV4PtrX = 1, kV4PtrY = 11;
constexpr float kMaxSpeed = 1.0f + 255.0f / 32.0f;

int WritePadded(const char* s, size_t len, uint8_t* buf, int cap) {
    int n = (int)len + 1;
    int padded = (n + 3) & ~3;
    if (padded > cap) return 0;
    std::memcpy(buf, s, len);
    for (int i = (int)len; i < padded; ++i) buf[i] = 0;
    return padded;
}

// Minimal UTF-8 decoder (invalid bytes are skipped).
std::vector<uint32_t> DecodeUtf8(const std::string& s) {
    std::vector<uint32_t> out;
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp; int extra;
        if (c < 0x80) { cp = c; extra = 0; }
        else if ((c >> 5) == 0x6) { cp = c & 0x1F; extra = 1; }
        else if ((c >> 4) == 0xE) { cp = c & 0x0F; extra = 2; }
        else if ((c >> 3) == 0x1E) { cp = c & 0x07; extra = 3; }
        else { ++i; continue; }
        if (extra > 0 && i + extra >= s.size()) break;   // truncated sequence at the end
        bool ok = true;
        for (int k = 1; k <= extra; ++k) {
            unsigned char cc = (unsigned char)s[i + k];
            if ((cc >> 6) != 0x2) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        i += ok ? extra + 1 : 1;
        if (ok) out.push_back(cp);
    }
    return out;
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= 0x20) ++a;
    while (b > a && (unsigned char)s[b - 1] <= 0x20) --b;
    return s.substr(a, b - a);
}

}  // namespace

bool AvatarLyrics::Init() {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
    m_wsa = true;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    m_sock = (void*)s;
    m_index.reserve(kAvatarGlyphCount * 2);
    for (int i = 0; i < kAvatarGlyphCount; ++i) m_index.emplace(kAvatarGlyphs[i], i);
    m_status = i18n::t("Ready", "就绪", "就緒");
    return true;
}

void AvatarLyrics::Shutdown() {
    if (m_sock) {
        if (m_visible) SendPkt(Keep(kPtrHide));
        closesocket((SOCKET)m_sock);
        m_sock = nullptr;
    }
    if (m_wsa) { WSACleanup(); m_wsa = false; }
}

void AvatarLyrics::SetTarget(const char* host, int port) {
    m_host = host ? host : "127.0.0.1";
    m_port = port;
}

void AvatarLyrics::SetProtocol(int v) {
    bool v4 = v >= 4;
    if (v4 == m_v4) return;
    if (m_visible) Hide(); else Reset();
    m_v4 = v4;
    m_key.clear();   // rebuild entries (speeds) with the new protocol
}

bool AvatarLyrics::SendInt(const char* addr, int v) {
    if (!m_sock) return false;
    uint8_t buf[128];
    int off = WritePadded(addr, std::strlen(addr), buf, sizeof(buf));
    if (!off) return false;
    int n = WritePadded(",i", 2, buf + off, sizeof(buf) - off);
    if (!n) return false;
    off += n;
    uint32_t be = htonl((uint32_t)v);
    std::memcpy(buf + off, &be, 4);
    off += 4;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)m_port);
    inet_pton(AF_INET, m_host.c_str(), &a.sin_addr);
    return sendto((SOCKET)m_sock, (const char*)buf, off, 0, (sockaddr*)&a, sizeof(a)) != SOCKET_ERROR;
}

AvatarLyrics::Pkt AvatarLyrics::Keep(int ptr) const {
    Pkt p{};
    p.ptr = ptr;
    for (int j = 0; j < kK; ++j) { p.h[j] = std::max(m_last_h[j], 0); p.l[j] = std::max(m_last_l[j], 0); }
    return p;
}

void AvatarLyrics::SendPkt(const Pkt& p) {
    // value parameters first, pointer last: the avatar acts on the pointer change
    if (m_v4) {
        char addr[64];
        for (int j = 0; j < kK; ++j) {
            snprintf(addr, sizeof(addr), "/avatar/parameters/LyrH%d", j); SendInt(addr, p.h[j]);
            snprintf(addr, sizeof(addr), "/avatar/parameters/LyrL%d", j); SendInt(addr, p.l[j]);
        }
    } else {
        SendInt("/avatar/parameters/LyrHi", p.h[0]);
        SendInt("/avatar/parameters/LyrLo", p.l[0]);
    }
    SendInt("/avatar/parameters/LyrPtr", p.ptr);
    m_last_ptr = p.ptr;
    for (int j = 0; j < kK; ++j) { m_last_h[j] = p.h[j]; m_last_l[j] = p.l[j]; }
}

std::vector<int> AvatarLyrics::Glyphs(const std::string& utf8) const {
    std::vector<int> g;
    bool last_space = true;
    for (uint32_t cp : DecodeUtf8(utf8)) {
        if (cp == 0x3000 || cp == '\t' || cp == 0xA0) cp = ' ';
        if (cp < 0x20) continue;
        if (cp == ' ') { if (last_space) continue; last_space = true; }
        else last_space = false;
        auto it = m_index.find(cp);
        if (it == m_index.end()) {
            // full-width <-> half-width fallback
            uint32_t alt = 0;
            if (cp >= 0xFF01 && cp <= 0xFF5E) alt = cp - 0xFEE0;
            else if (cp >= 0x21 && cp <= 0x7E) alt = cp + 0xFEE0;
            if (alt) it = m_index.find(alt);
        }
        if (it == m_index.end()) continue;   // not on the avatar atlas: drop
        g.push_back(it->second);
        if ((int)g.size() >= kMaxGlyphs) break;
    }
    while (!g.empty() && g.back() == 0) g.pop_back();   // trailing space (glyph 0 = ' ')
    return g;
}

void AvatarLyrics::BuildEntries(const std::vector<lyrics::LrcLine>& lines) {
    m_entries.clear();
    int with_trans = 0;
    for (const auto& l : lines) {
        std::string orig = l.text, trans = l.translation;
        size_t nl = orig.find('\n');
        if (nl != std::string::npos) {
            if (trans.empty()) trans = orig.substr(nl + 1);
            orig.resize(nl);
        }
        orig = Trim(orig); trans = Trim(trans);
        if (orig.empty()) continue;
        Entry e{l.ms, Glyphs(orig), Glyphs(trans)};
        if (e.orig.empty()) continue;
        if (!e.trans.empty()) ++with_trans;
        m_entries.push_back(std::move(e));
    }
    // a song counts as translated when at least a third of its lines carry a translation
    m_trans_mode = !m_entries.empty() && with_trans * 3 >= (int)m_entries.size();

    // v4 transition speed: the write-out + write-in (3.2 s at speed 1) should take at most ~55% of the
    // shorter of the gaps around the line, so rap lines still get a readable hold
    const int n = (int)m_entries.size();
    for (int k = 0; k < n; ++k) {
        int64_t prev = k > 0 ? m_entries[k].ms - m_entries[k - 1].ms : 8000;
        int64_t next = k + 1 < n ? m_entries[k + 1].ms - m_entries[k].ms : 8000;
        double gap = (double)std::max<int64_t>(std::min(prev, next), 200);
        double s = (double)(kOutMs + kInMs) / (0.55 * gap);
        (void)s;
        // 12-21: the user wants the approved soft write-in / write-out on every song, no speed-up (rap included)
        m_entries[k].speed = 1.0f;
    }
}

void AvatarLyrics::Reset() {
    m_queue.clear();
    m_shown = INT_MIN / 2;
    m_staged = INT_MIN / 2;
}

void AvatarLyrics::Hide() {
    m_queue.clear();
    Pkt p = Keep(kPtrHide);
    if (m_v4) p.h[0] = 0;                    // hide at the approved speed
    if (m_last_ptr == kPtrHide) p.ptr = 0;   // never resend the same pointer
    SendPkt(p);
    m_visible = false;
    m_next_send = clock::now() + std::chrono::milliseconds(m_packet_ms);
    Reset();
}

int AvatarLyrics::LinePackets(size_t glyphs) const {
    return m_v4 ? (int)((glyphs + kK - 1) / kK) : (int)glyphs;
}

int64_t AvatarLyrics::StepTime(int step) const {
    if (step < 0) return INT64_MIN;   // roll prime: right away
    const auto& e = m_entries[step];
    return e.ms - (int64_t)std::lround(kOutMs / e.speed) - m_lead_ms;
}

// Queue for one step. ROLL: next line -> X, then the roll command at the step time.
// TRANS: original -> X, translation -> Y, then 111 (original) and 113 (translation).
// The 111 command may overtake unfinished translation writes; 113 always follows them.
void AvatarLyrics::Stage(int step) {
    m_queue.clear();
    const int n = (int)m_entries.size();
    static const std::vector<int> none;
    const int ptrX = m_v4 ? kV4PtrX : kV3PtrX, ptrY = m_v4 ? kV4PtrY : kV3PtrY;
    auto push_line = [&](const std::vector<int>& g, int base, int len_ptr, bool y) {
        if (m_v4) {
            for (int p0 = 0; p0 * kK < (int)g.size(); ++p0) {
                Pkt p{}; p.ptr = base + p0; p.y = y;
                for (int j = 0; j < kK; ++j) {
                    int i = p0 * kK + j;
                    int gi = i < (int)g.size() ? g[i] : 0;
                    p.h[j] = gi >> 8; p.l[j] = gi & 0xFF;
                }
                m_queue.push_back(p);
            }
        } else {
            for (int i = 0; i < (int)g.size(); ++i) {
                Pkt p{}; p.ptr = base + i; p.h[0] = g[i] >> 8; p.l[0] = g[i] & 0xFF; p.y = y;
                m_queue.push_back(p);
            }
        }
        Pkt len{}; len.ptr = len_ptr; len.l[0] = (int)g.size(); len.y = y;
        m_queue.push_back(len);
    };
    auto cmd = [&](int ptr, int s) {
        Pkt p{}; p.ptr = ptr; p.cmd = true; p.due = StepTime(s);
        p.speed = m_v4 ? std::clamp((int)std::lround((m_entries[s].speed - 1.0f) * 32.0f), 0, 255) : -1;
        m_queue.push_back(p);
    };
    if (m_trans_mode) {
        const auto& e = m_entries[step];
        push_line(e.orig, ptrX, kPtrLenX, false);
        if (!e.trans.empty()) push_line(e.trans, ptrY, kPtrLenY, true);
        cmd(kPtrTrans, step);
        if (!e.trans.empty()) cmd(kPtrTransB, step);
    } else {
        push_line(step + 1 < n ? m_entries[step + 1].orig : none, ptrX, kPtrLenX, false);
        if (step >= 0) cmd(kPtrRoll, step);
        else { Pkt p{}; p.ptr = kPtrRoll; p.cmd = true; p.due = INT64_MIN; p.speed = 0; m_queue.push_back(p); }   // roll prime
    }
    m_staged = step;
}

void AvatarLyrics::Pump(int64_t pos_ms) {
    auto now = clock::now();
    if (m_queue.empty() || now < m_next_send) return;
    // a due show command may jump over pending translation writes
    size_t pick = 0;
    for (size_t i = 0; i < m_queue.size(); ++i) {
        if (!m_queue[i].cmd) { if (m_queue[i].y) continue; break; }
        if (i > 0 && m_queue[i].due <= pos_ms && m_queue[i].ptr != kPtrTransB) pick = i;
        break;
    }
    Pkt p = m_queue[pick];
    if (pick == 0 && p.cmd && p.due > pos_ms) return;       // command not due yet
    if (p.cmd) {
        // commands keep the last values (v4: LyrH0 carries the transition speed)
        Pkt k = Keep(p.ptr);
        if (m_v4 && p.speed >= 0) k.h[0] = p.speed;
        k.cmd = true; k.due = p.due;
        p = k;
    }
    if (p.ptr == m_last_ptr) {
        // same pointer twice in a row would not re-trigger the avatar: park on 0 for one tick
        SendPkt(Keep(0));
    } else {
        m_queue.erase(m_queue.begin() + pick);
        SendPkt(p);
        if (p.ptr == kPtrRoll || p.ptr == kPtrTrans) { m_shown = m_staged; m_visible = true; }
        if (p.ptr == kPtrTransB) m_trans_dropped = false;
    }
    m_next_send = now + std::chrono::milliseconds(m_packet_ms);
}

void AvatarLyrics::Update(bool enabled, const std::string& song_key,
                          const std::vector<lyrics::LrcLine>* lines, int64_t pos_ms, bool playing) {
    if (!m_sock) { m_status = i18n::t("Could not open the network port", "网络端口打开失败", "網路連接埠開啟失敗"); return; }
    const bool have = enabled && lines && !lines->empty() && !song_key.empty();
    if (!have) {
        if (m_visible) Hide();
        else Reset();
        m_key.clear();
        m_status = !enabled ? i18n::t("Off", "未开启", "未開啟") : i18n::t("Waiting for lyrics...", "等待歌词…", "等待歌詞…");
        return;
    }
    if (song_key != m_key) {
        m_key = song_key;
        BuildEntries(*lines);
        if (m_visible) Hide(); else Reset();
    }
    if (m_entries.empty()) { m_status = i18n::t("This song has no lyrics to show", "这首歌没有能显示的歌词", "這首歌沒有能顯示的歌詞"); return; }

    const int n = (int)m_entries.size();
    int due = -1;   // latest step whose show time has passed
    for (int k = 0; k < n; ++k) { if (StepTime(k) <= pos_ms) due = k; else break; }
    // roll needs the step before as a primer (it puts the current line into "next")
    const int base = m_trans_mode ? due : due - 1;
    if (m_shown > due) { m_queue.clear(); m_shown = base - 1; m_staged = INT_MIN / 2; }   // seek backwards
    const int target = std::max(std::max(m_shown + 1, base), m_trans_mode ? 0 : -1);

    const bool tail = (m_staged == m_shown);   // queue holds only the translation leftovers of the shown line
    if (tail && !m_queue.empty() && target < n) {
        // drop the rest of the translation only if that gets the next original out on time
        // (if the next line is late either way, the translation is worth finishing)
        const int64_t slack = 300;
        int64_t need = (int64_t)(LinePackets(m_entries[target].orig.size()) + 2) * m_packet_ms;
        int64_t tail_cost = (int64_t)m_queue.size() * m_packet_ms;
        bool on_time_if_dropped = pos_ms + need <= StepTime(target) + slack;
        bool on_time_if_kept = pos_ms + tail_cost + need <= StepTime(target) + slack;
        if (on_time_if_dropped && !on_time_if_kept) { m_queue.clear(); m_trans_dropped = true; }
    }
    if (target < n) {
        // a line that is being written is finished (restarting would never catch up);
        // only restart when far behind, e.g. after seeking forward
        if (m_queue.empty() ? m_staged != target : (!tail && m_staged < due - 2)) Stage(target);
    }
    Pump(pos_ms);

    char buf[256];
    if (m_shown < 0)
        snprintf(buf, sizeof(buf), "%s", i18n::t("Getting the first line ready...", "准备中，第一句马上开始", "準備中，第一句馬上開始"));
    else
        snprintf(buf, sizeof(buf), m_trans_mode ? i18n::t("Sending line %d of %d (with translation)", "正在发送第 %d / %d 句（含翻译）", "正在發送第 %d / %d 句（含翻譯）")
                                                : i18n::t("Sending line %d of %d", "正在发送第 %d / %d 句", "正在發送第 %d / %d 句"),
                 std::min(m_shown + 1, n), n);
    m_status = buf;
    if (m_trans_mode && m_trans_dropped) m_status += i18n::t(" · one translation was skipped (no time)", " · 有一句翻译来不及发送，已跳过", " · 有一句翻譯來不及發送，已跳過");
    if (!playing) m_status += i18n::t(" · paused", " · 已暂停", " · 已暫停");
}

}
