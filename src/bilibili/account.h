#pragma once
#include "parser.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace bilibili {
// Session from the official web QR login. Cookies live in memory and in an
// encrypted file; only the parser sends them, and only to Bilibili API hosts.
struct Account {
    std::string sessdata, bili_jct, user_id, user_id_md5;
    int64_t expires=0;          // unix seconds from the login response, 0 = unknown
    // Display-only profile from /x/web-interface/nav.
    int64_t mid=0;
    int level=0, vip_type=0;
    bool vip=false;
    std::string name, face, vip_label;
    bool LoggedIn() const { return !sessdata.empty(); }
    std::string CookieHeader() const;
};

enum class QrStatus { Failed, Waiting, Scanned, Expired, Confirmed };
struct QrTicket { std::string url, key; };
// fatal: the login was confirmed but unusable; polling again would only report "expired".
struct QrPollResult { QrStatus status=QrStatus::Failed; bool fatal=false; std::string message; Account account; };
enum class ProfileStatus { Ok, LoggedOut, Failed };

bool QrGenerate(QrTicket& ticket,std::string& error,const Transport& transport={});
QrPollResult QrPoll(const std::string& key,const Transport& transport={});
// Fills the display fields. LoggedOut means Bilibili no longer accepts the cookies.
ProfileStatus FetchProfile(Account& account,std::string& error,const Transport& transport={});
// Best-effort server-side logout; deleting local data is up to the caller.
bool Logout(const Account& account,const Transport& transport={});
// Small JPEG avatar from Bilibili's image CDN, for util::CreateCircularTexture.
bool FetchAvatar(const Account& account,std::vector<uint8_t>& bytes,const Transport& transport={});
// Cookies carried by the crossDomain URL of a confirmed QR poll.
bool AccountFromLoginUrl(const std::string& url,Account& account);

// AES-256-GCM with a fresh random key per save; the key is wrapped by DPAPI
// for the current Windows user. Plaintext never touches the disk.
bool SaveAccount(const std::filesystem::path& file,const Account& account);
bool LoadAccount(const std::filesystem::path& file,Account& account);
void DeleteAccount(const std::filesystem::path& file);
}
