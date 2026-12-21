#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bilibili {
enum class ErrorCode { None, NoBv, ShortlinkFailed, Network, Api, NoStream,
    JsonInvalid, InvalidPage, Offline, Restricted, SeparateStreams };
struct Page { int number=1; int64_t cid=0; std::string title; int duration=0; };
struct Quality { int id=0; std::string label; };
struct Stream { std::string url, label, format; };
// cookie: Cookie header value from the user's own QR login (Account::CookieHeader),
// empty for guest requests. It is sent only to Bilibili API hosts.
// vip: the account has 大会员, used only to explain quality downgrades.
struct ParseOptions { int page=0; int quality=0; std::string cookie; bool vip=false; };
struct ParseResult {
    bool ok=false, live=false;
    ErrorCode error=ErrorCode::None;
    int api_code=0, http_status=0;
    std::string bvid,title,url,format,quality,node,message,warning,source_url;
    int page=1, actual_quality=0, requested_quality=0;
    std::vector<Page> pages;
    std::vector<Quality> qualities;
    std::vector<Stream> streams;
};
// Test seam; empty members use WinHTTP.
struct Transport {
    std::function<bool(const std::string&,const std::string&,std::string&,int&)> get;
    std::function<bool(const std::string&,const std::string&,std::string&,int&)> redirect;
    std::function<bool(const std::string&,const std::string&,const std::string&,std::string&,int&)> post;
    // No redirects; exposes Set-Cookie values and Location (QR login). See net::HttpGetRaw.
    std::function<bool(const std::string&,const std::string&,std::string&,int&,std::vector<std::string>&,std::string&)> raw;
};
// Browser-like request headers shared by the parser and the account module.
std::string RequestHeaders(const std::string& cookie={});
ParseResult Parse(const std::string& input, const ParseOptions& options={}, const Transport& transport={});
std::string QualityLabel(int quality,bool live=false);
}
