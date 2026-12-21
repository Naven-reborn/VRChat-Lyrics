#pragma once
#include "../lyrics/lrc_parser.h"
#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace osc {

// Sends lyrics to a lyrics effect on the avatar (e.g. World Lyrics) through synced Int avatar parameters.
//
// Protocol v3 (older lyric effects): LyrPtr / LyrHi / LyrLo, one glyph per packet.
//   LyrPtr 1..48   back buffer X glyph (ptr-1) = LyrHi * 256 + LyrLo
//   LyrPtr 49..96  back buffer Y glyph (ptr-49)
//
// Protocol v4 (fast, World Lyrics): LyrPtr / LyrH0..4 / LyrL0..4, five glyphs per packet + transition speed.
//   LyrPtr 1..10   back buffer X glyphs 5*(ptr-1)+j  = LyrHj * 256 + LyrLj
//   LyrPtr 11..20  back buffer Y glyphs 5*(ptr-11)+j
//   commands carry the transition speed in LyrH0: speed = 1 + LyrH0 / 32 (short / rap lines write out and in faster)
//
// Both:
//   LyrPtr 100/101 length of X / Y = LyrLo (v4: LyrL0)
//   LyrPtr 110     ROLL  (no translation): prev <- cur, cur <- next, next <- X
//   LyrPtr 111     TRANS original: cur <- X
//   LyrPtr 113     TRANS translation: translation <- Y (may follow 111 late)
//   LyrPtr 112     hide
// The avatar latches X/Y as soon as a command arrives, so writing the next line can start right away.
// Show commands go out (kOutMs / speed) before the lyric line (the avatar writes the old text out first).
// Each packet is held for one sync tick (packet_ms) so remote players see every value.
class AvatarLyrics {
public:
    static constexpr int kOutMs = 1200;     // must match the avatar write-out time
    static constexpr int kInMs = 2000;      // must match the avatar write-in time
    static constexpr int kK = 5;            // glyphs per packet in v4

    bool Init();
    void Shutdown();
    void SetTarget(const char* host, int port);
    void SetPacketMs(int ms) { m_packet_ms = ms < 60 ? 60 : ms; }
    void SetLeadMs(int ms)   { m_lead_ms = ms; }
    void SetProtocol(int v);  // 3 or 4 (switching resets the stream)

    // Call every frame. lines may be null (no lyrics). song_key identifies the track.
    void Update(bool enabled, const std::string& song_key,
                const std::vector<lyrics::LrcLine>* lines, int64_t pos_ms, bool playing);

    // Short human-readable state for the UI (UTF-8).
    const std::string& Status() const { return m_status; }

private:
    struct Entry { int64_t ms; std::vector<int> orig, trans; float speed = 1; };
    struct Pkt { int ptr; int h[kK]; int l[kK]; bool cmd = false; int64_t due = 0; bool y = false; int speed = -1; };
    using clock = std::chrono::steady_clock;

    void Reset();
    void BuildEntries(const std::vector<lyrics::LrcLine>& lines);
    std::vector<int> Glyphs(const std::string& utf8) const;
    void Stage(int step);
    void Hide();
    bool SendInt(const char* addr, int v);
    void SendPkt(const Pkt& p);
    Pkt Keep(int ptr) const;            // a packet that keeps the last sent values
    int  LinePackets(size_t glyphs) const;
    int64_t StepTime(int step) const;   // when the show command for this step should go out (song ms)
    void Pump(int64_t pos_ms);

    void* m_sock = nullptr;
    bool m_wsa = false;
    std::string m_host = "127.0.0.1";
    int m_port = 9000;
    int m_packet_ms = 150;
    int m_lead_ms = 0;
    bool m_v4 = true;

    std::unordered_map<uint32_t, int> m_index;   // codepoint -> glyph id

    std::string m_key;
    std::vector<Entry> m_entries;
    bool m_trans_mode = false;
    bool m_trans_dropped = false;  // last staged line went out without its translation
    bool m_visible = false;         // something is on the avatar
    int  m_shown = -1000000;        // last step whose show command went out
    int  m_staged = -1000000;       // step whose text is (being) written into the back buffers
    std::deque<Pkt> m_queue;        // write packets of the staged step
    clock::time_point m_next_send{};
    int  m_last_ptr = -1, m_last_h[kK] = {-1, -1, -1, -1, -1}, m_last_l[kK] = {-1, -1, -1, -1, -1};
    int64_t m_pos = 0;
    std::string m_status;
};

}
