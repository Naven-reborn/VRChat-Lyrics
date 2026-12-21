#pragma once
#include "parser.h"
#include "account.h"
#include "../net/winhttp_client.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

namespace bilibili {
inline void ParserChecks(std::ostream& report) {
    auto check=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    const std::string view=R"({"code":0,"data":{"bvid":"BV1xx411c7mu","title":"Fixture","pages":[{"page":1,"cid":101,"part":"First"},{"page":2,"cid":102,"part":"Second"}]}})";
    std::string play=R"({"code":0,"data":{"quality":16,"accept_quality":[80,64,16],"accept_description":["1080P","720P","360P"],"durl":[{"url":"https://test.bilivideo.com/movie.mp4?token=fixture","backup_url":["https://backup.bilivideo.com/movie.mp4?token=fixture"]}]}})";
    std::string requested;
    int gets=0;
    Transport transport;
    transport.get=[&](const std::string& url,const std::string&,std::string& body,int& status){
        ++gets;status=200;
        if(url.find("/view?")!=std::string::npos)body=view;
        else {requested=url;body=play;}return true;
    };
    transport.redirect=[](const std::string&,const std::string&,std::string& target,int& status){
        status=302;target="https://www.bilibili.com/video/BV1xx411c7mu/?p=2";return true;
    };
    auto result=Parse("https://www.bilibili.com/video/BV1xx411c7mu/?p=2",{0,64},transport);
    check(result.ok&&result.page==2&&result.pages.size()==2,"Bili page list");
    check(requested.find("cid=102")!=std::string::npos&&requested.find("qn=64")!=std::string::npos,"Bili selected page/quality request");
    check(result.actual_quality==16&&!result.warning.empty()&&result.streams.size()==2,"Bili quality downgrade / backup");
    check(Parse("BV1xx411c7mu",{3,0},transport).error==ErrorCode::InvalidPage,"Bili invalid page must not clamp silently");
    {
        // Login cookie: every API request carries it, the short-link resolver never does,
        // and automatic quality asks for the account's top tier.
        std::vector<std::pair<std::string,std::string>> seen;
        std::string redirect_headers;
        Transport login;
        login.get=[&](const std::string& url,const std::string& headers,std::string& body,int& status){
            seen.push_back({url,headers});status=200;
            body=url.find("/view?")!=std::string::npos?view:play;return true;
        };
        login.redirect=[&](const std::string&,const std::string& headers,std::string& target,int& status){
            redirect_headers=headers;status=302;target="https://www.bilibili.com/video/BV1xx411c7mu/";return true;
        };
        ParseOptions signed_in;
        signed_in.cookie="SESSDATA=abc%2C1%2Cdef*11; bili_jct=0123; DedeUserID=1; DedeUserID__ckMd5=ff";
        auto signed_result=Parse("分享 https://b23.tv/fixture",signed_in,login);
        check(signed_result.ok && !seen.empty(),"signed-in parse");
        check(redirect_headers.find("Cookie:")==std::string::npos,"short link never receives the login cookie");
        for(const auto& request:seen)
            check(request.second.find("Cookie: "+signed_in.cookie+"\r\n")!=std::string::npos,"API requests carry the login cookie");
        check(seen.back().first.find("qn=127")!=std::string::npos && seen.back().first.find("platform=html5")!=std::string::npos,
            "signed-in automatic asks for the top tier as html5 MP4");
        // Downgrade wording (fixture always answers 360P). Up to 1080P only needs a login,
        // so a signed-in miss there is the MP4 single-file ceiling, never 大会员.
        signed_in.quality=80;
        signed_result=Parse("BV1xx411c7mu",signed_in,login);
        check(signed_result.warning.find("音视频分离")!=std::string::npos && signed_result.warning.find("大会员")==std::string::npos &&
              signed_result.warning.find("登录")==std::string::npos,"signed-in 1080P miss names the single-file limit, not membership");
        signed_in.quality=112;
        check(Parse("BV1xx411c7mu",signed_in,login).warning.find("大会员清晰度")!=std::string::npos,"non-VIP asking 1080P+ is told it is a 大会员 tier");
        signed_in.vip=true;
        signed_result=Parse("BV1xx411c7mu",signed_in,login);
        check(signed_result.warning.find("音视频分离")!=std::string::npos && signed_result.warning.find("大会员")==std::string::npos,
            "VIP miss names the single-file limit");
        check(Parse("BV1xx411c7mu",{0,64},login).warning.find("可能需要登录")!=std::string::npos,"guest downgrade mentions login as one possibility");
        seen.clear();
        Parse("BV1xx411c7mu",{},login);
        for(const auto& request:seen)check(request.second.find("Cookie:")==std::string::npos,"guest requests carry no cookie");
        check(seen.back().first.find("qn=80")!=std::string::npos,"guest automatic stays at 1080P");
        seen.clear();
        ParseOptions injected;injected.cookie="SESSDATA=x\r\nX-Injected: 1";
        Parse("BV1xx411c7mu",injected,login);
        for(const auto& request:seen)check(request.second.find("X-Injected")==std::string::npos,"CR/LF cookie is never sent");
    }
    check(Parse("分享：https://b23.tv/fixture?p=1",{},transport).page==1,"Bili explicit p=1 beats redirect p=2");
    check(Parse("分享：https://b23.tv/fixture",{},transport).page==2,"Bili shared short link");
    const int previous_gets=gets;
    check(!Parse("https://bilibili.com.evil.example/video/BV1xx411c7mu",{},transport).ok&&gets==previous_gets,"Bili rejects unrelated hosts");
    check(!Parse("file:///private",{},transport).ok,"Bili invalid input");
    play=R"({"code":0,"data":{"quality":80,"dash":{"video":[{"baseUrl":"https://test.bilivideo.com/video.m4s"}]}}})";
    check(Parse("BV1xx411c7mu",{},transport).error==ErrorCode::SeparateStreams,"Bili must not return silent DASH as muxed");
    play=R"({"code":-403,"message":"Access denied"})";
    check(Parse("BV1xx411c7mu",{},transport).error==ErrorCode::Restricted,"Bili access restriction surfaced");
    check(Parse("BV1xx411c7mu",{},transport).message.find("登录")!=std::string::npos,"guest restriction suggests signing in");
    {
        ParseOptions signed_in;signed_in.cookie="SESSDATA=x";
        check(Parse("BV1xx411c7mu",signed_in,transport).message.find("登录")==std::string::npos,"signed-in restriction has no sign-in hint");
    }
    play="not json";
    check(Parse("BV1xx411c7mu",{},transport).error==ErrorCode::JsonInvalid,"Bili malformed JSON");
    transport.get=[](const std::string&,const std::string&,std::string& body,int& status){status=200;body=R"({"code":0,"data":{"room_id":123,"live_status":0}})";return true;};
    check(Parse("https://live.bilibili.com/6",{},transport).error==ErrorCode::Offline,"Bili offline room");
    transport.get=[](const std::string& url,const std::string&,std::string& body,int& status){
        status=200;
        body=url.find("room_init")!=std::string::npos?R"({"code":0,"data":{"room_id":123,"live_status":1}})":
            R"({"code":0,"data":{"live_status":1,"playurl_info":{"playurl":{"g_qn_desc":[{"qn":10000,"desc":"原画"},{"qn":250,"desc":"超清"}],)"
            R"("stream":[{"protocol_name":"http_hls","format":[{"format_name":"ts","codec":[{"codec_name":"avc","current_qn":250,)"
            R"("accept_qn":[10000,250],"base_url":"/live-bvc/1/live_1.m3u8?","url_info":[{"host":"https://cn-test.bilivideo.com","extra":"expires=1"}]}]}]}]}}}})";
        return true;
    };
    const auto live_guest=Parse("https://live.bilibili.com/6",{0,10000},transport);
    check(live_guest.ok && live_guest.actual_quality==250 && live_guest.warning.find("登录 B 站账号")!=std::string::npos,
        "guest live downgrade suggests signing in");
    {
        ParseOptions live_signed;live_signed.quality=10000;live_signed.cookie="SESSDATA=x";
        check(Parse("https://live.bilibili.com/6",live_signed,transport).warning.find("直播间当前没有提供")!=std::string::npos,
            "signed-in live downgrade blames the room, not the login");
    }
    check(QualityLabel(112)=="1080P 高码率","Bili quality 112 is not 1440P");
    report<<"PASS: Bili page/quality selection, downgrade, backup, short links, invalid page, hostile host, DASH guard, restriction, malformed JSON, offline\n";
    report<<"PASS: login cookie only on API hosts, never on short links, top-tier automatic quality, guest unchanged, CR/LF guard\n";
}

// QR login responses, cookie parsing and encrypted storage. Fixtures only; no network.
inline void AccountChecks(std::ostream& report,const std::filesystem::path& scratch) {
    auto check=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    Transport t;
    std::string poll_body;
    t.get=[&](const std::string& url,const std::string&,std::string& body,int& status){
        status=200;
        body=url.find("/qrcode/generate")!=std::string::npos?
            R"({"code":0,"data":{"url":"https://account.bilibili.com/h5/account-h5/auth/scan-web?navhide=1&callback=close&qrcode_key=0123456789abcdef0123456789abcdef&from=","qrcode_key":"0123456789abcdef0123456789abcdef"}})":
            poll_body;
        return true;
    };
    // Poll and crossDomain hops go through the raw seam (Set-Cookie / Location visible).
    struct Hop { int status=200; std::string body, location; std::vector<std::string> cookies; };
    Hop poll;
    std::vector<std::string> followed;
    Hop ticket_hop;
    t.raw=[&](const std::string& url,const std::string&,std::string& body,int& status,
              std::vector<std::string>& cookies,std::string& location){
        const Hop& hop=url.find("/qrcode/poll")!=std::string::npos?poll:(followed.push_back(url),ticket_hop);
        status=hop.status;body=hop.body;cookies=hop.cookies;location=hop.location;
        return true;
    };
    QrTicket ticket;std::string error;
    check(QrGenerate(ticket,error,t) && ticket.key.size()==32 && ticket.url.rfind("https://account.bilibili.com/",0)==0,"QR ticket");
    poll.body=R"({"code":0,"data":{"url":"","code":86101,"message":"未扫码"}})";
    check(QrPoll(ticket.key,t).status==QrStatus::Waiting,"QR waiting");
    poll.body=R"({"code":0,"data":{"url":"","code":86090,"message":"二维码已扫码未确认"}})";
    check(QrPoll(ticket.key,t).status==QrStatus::Scanned,"QR scanned");
    poll.body=R"({"code":0,"data":{"url":"","code":86038,"message":"二维码已失效"}})";
    check(QrPoll(ticket.key,t).status==QrStatus::Expired,"QR expired");

    // Current format (2026-08+): ticket link, credentials only in the poll's Set-Cookie headers.
    const std::string ticket_body=R"({"code":0,"data":{"url":"https://passport.biligame.com/x/passport-login/web/crossDomain?ticket=t-0123456789&gourl=https%3A%2F%2Fwww.bilibili.com","refresh_token":"r","code":0,"message":""}})";
    poll.body=ticket_body;
    poll.cookies={
        "SESSDATA=; Path=/; Domain=bilibili.com; Max-Age=0",
        "SESSDATA=s1%2C2000000000%2Cab*11CjBx-_y; Path=/; Domain=bilibili.com; Expires=Wed, 18 May 2033 03:33:20 GMT; HttpOnly; Secure",
        "bili_jct=0123456789abcdef0123456789abcdef; Path=/; Domain=bilibili.com; Expires=Wed, 18 May 2033 03:33:20 GMT",
        "DedeUserID=4242; Path=/; Domain=bilibili.com; Expires=Wed, 18 May 2033 03:33:20 GMT",
        "DedeUserID__ckMd5=c0ffee; Path=/; Domain=bilibili.com; Expires=Wed, 18 May 2033 03:33:20 GMT",
        "sid=abc; Path=/; Domain=bilibili.com"};
    auto confirmed=QrPoll(ticket.key,t);
    check(confirmed.status==QrStatus::Confirmed && confirmed.account.mid==4242 && followed.empty(),"QR confirmed via poll Set-Cookie");
    check(confirmed.account.CookieHeader()=="SESSDATA=s1%2C2000000000%2Cab*11CjBx-_y; bili_jct=0123456789abcdef0123456789abcdef; DedeUserID=4242; DedeUserID__ckMd5=c0ffee",
        "Set-Cookie credentials keep browser encoding; deletion cookie ignored");
    check(confirmed.account.expires==2000000000,"SESSDATA expiry from Set-Cookie Expires");

    // Current format, cookies only arrive while following the ticket link.
    poll.cookies={"sid=abc; Path=/"};
    ticket_hop.status=302;ticket_hop.location="https://www.bilibili.com/";
    ticket_hop.cookies={"SESSDATA=s2%2C2000000000%2Ccd*11; Path=/; Domain=biligame.com","bili_jct=fedcba9876543210fedcba9876543210; Path=/","DedeUserID=77; Path=/"};
    auto followed_login=QrPoll(ticket.key,t);
    check(followed_login.status==QrStatus::Confirmed && followed.size()==1 && followed[0].rfind("https://passport.biligame.com/",0)==0 &&
          followed_login.account.CookieHeader()=="SESSDATA=s2%2C2000000000%2Ccd*11; bili_jct=fedcba9876543210fedcba9876543210; DedeUserID=77",
        "ticket link followed once and its Set-Cookie used");

    // A ticket on any other host is never requested.
    followed.clear();
    poll.body=R"({"code":0,"data":{"url":"https://passport.evil.example/x/crossDomain?ticket=t","code":0}})";
    auto foreign=QrPoll(ticket.key,t);
    check(foreign.status==QrStatus::Failed && foreign.fatal && followed.empty(),"foreign ticket host never followed");
    check(foreign.message.find("sid")!=std::string::npos && foreign.message.find("abc")==std::string::npos,
        "diagnostics name cookies without values");

    // Older format: cookies in the crossDomain URL query.
    poll.cookies.clear();
    poll.body=R"({"code":0,"data":{"url":"https://passport.biligame.com/x/passport-login/web/crossDomain?DedeUserID=4242&DedeUserID__ckMd5=c0ffee&Expires=1790000000&SESSDATA=s1,1790000000,ab*11&bili_jct=0123456789abcdef0123456789abcdef&gourl=https%3A%2F%2Fwww.bilibili.com","code":0,"message":""}})";
    auto legacy=QrPoll(ticket.key,t);
    check(legacy.status==QrStatus::Confirmed && legacy.account.expires==1790000000 &&
          legacy.account.CookieHeader()=="SESSDATA=s1%2C1790000000%2Cab*11; bili_jct=0123456789abcdef0123456789abcdef; DedeUserID=4242; DedeUserID__ckMd5=c0ffee",
        "older URL format still accepted");

    poll.body=R"({"code":0,"data":{"url":"https://x/?SESSDATA=a b&bili_jct=1","code":0}})";
    const auto unsafe=QrPoll(ticket.key,t);
    check(unsafe.status==QrStatus::Failed && unsafe.fatal && !unsafe.account.LoggedIn(),"unsafe cookie value rejected immediately");
    poll.body="<html>gateway error</html>";
    const auto transient=QrPoll(ticket.key,t);
    check(transient.status==QrStatus::Failed && !transient.fatal,"transient poll failure is retried");
    poll.status=502;poll.body=R"({"code":0,"data":{"code":86101}})";
    check(QrPoll(ticket.key,t).status==QrStatus::Failed,"HTTP error is a transient failure");
    poll.status=200;

    // SESSDATA alone is a usable session; sign-out without bili_jct stays local.
    Account minimal;
    check(AccountFromLoginUrl("https://x/?SESSDATA=only%2C1%2Cx*1",minimal) && minimal.CookieHeader()=="SESSDATA=only%2C1%2Cx*1","SESSDATA-only session");
    bool posted=false;
    Transport no_post;no_post.post=[&](const std::string&,const std::string&,const std::string&,std::string&,int&){posted=true;return true;};
    check(!Logout(minimal,no_post) && !posted,"no CSRF token, no server sign-out request");

    Account profile=confirmed.account;
    poll_body=R"({"code":0,"data":{"isLogin":true,"mid":4242,"uname":"测试","face":"https://i0.hdslb.com/bfs/face/x.jpg","level_info":{"current_level":6},"vipStatus":1,"vipType":2,"vip_label":{"text":"年度大会员"}}})";
    check(FetchProfile(profile,error,t)==ProfileStatus::Ok && profile.name=="测试" && profile.level==6 && profile.vip && profile.vip_label=="年度大会员",
        "profile fields");
    poll_body=R"({"code":-101,"message":"账号未登录","data":{"isLogin":false}})";
    check(FetchProfile(profile,error,t)==ProfileStatus::LoggedOut,"expired cookie detected");
    profile.face="https://evil.example/x.jpg";
    std::vector<uint8_t> avatar;
    check(!FetchAvatar(profile,avatar,t),"avatar only from Bilibili's image CDN");

    const auto file=scratch/"bilibili-account-check.dat";
    check(SaveAccount(file,confirmed.account),"encrypted save");
    std::ifstream in(file,std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
    in.close();
    check(raw.find("s1%2C")==std::string::npos && raw.find("0123456789abcdef")==std::string::npos && raw.find("4242")==std::string::npos,
        "no plaintext credentials on disk");
    Account loaded;
    check(LoadAccount(file,loaded) && loaded.CookieHeader()==confirmed.account.CookieHeader(),"encrypted round trip");
    std::string tampered=raw;tampered.back()^=1;
    {std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(tampered.data(),(std::streamsize)tampered.size());}
    Account rejected;
    check(!LoadAccount(file,rejected) && !rejected.LoggedIn(),"tampered file rejected");
    DeleteAccount(file);
    check(!std::filesystem::exists(file),"sign-out deletes the file");
    report<<"PASS: QR login states, cookie parsing, profile/expiry, avatar host guard, AES-256-GCM + DPAPI storage, tamper rejection\n";
}
inline int NetworkChecks() {
    std::ofstream log("bilibili-network-checks.txt");
    int failed=0;
    for(const auto& sample:std::vector<std::pair<std::string,ParseOptions>>{
        {"BV1xx411c7mu",{0,80}}, {"BV1xx411c7mu",{0,64}},
        {"https://www.bilibili.com/video/BV1bK411W797/?p=2",{0,16}},
        {"https://live.bilibili.com/6",{0,250}}}){
        const auto result=Parse(sample.first,sample.second);
        log<<sample.first<<" qn="<<sample.second.quality<<" ok="<<result.ok<<" page="<<result.page
            <<" pages="<<result.pages.size()<<" actual="<<result.actual_quality<<" format="<<result.format
            <<" streams="<<result.streams.size()<<" error="<<result.message<<'\n';
        if(!result.ok)++failed;
        if(result.ok&&result.live){
            std::string body;int status=0;
            const bool hls=net::HttpGet(result.url,"",body,status)&&body.rfind("#EXTM3U",0)==0;
            log<<"HLS manifest without Referer: "<<hls<<" HTTP "<<status<<'\n';if(!hls)++failed;
        }
        if(result.ok&&!result.live){
            std::string body;int status=0;
            const bool reachable=net::HttpGet(result.url,"Range: bytes=0-511\r\n",body,status)&&status==206;
            log<<"Media range without Referer: "<<reachable<<" HTTP "<<status<<" bytes="<<body.size()<<'\n';if(!reachable)++failed;
        }
    }
    {
        // Real passport endpoints through the raw (Set-Cookie aware) GET; nobody scans.
        QrTicket ticket;std::string error;
        const bool generated=QrGenerate(ticket,error);
        const auto state=generated?QrPoll(ticket.key).status:QrStatus::Failed;
        log<<"QR login generate="<<generated<<" poll="<<(int)state<<" (Waiting="<<(int)QrStatus::Waiting<<") "<<error<<'\n';
        if(!generated || state!=QrStatus::Waiting)++failed;
    }
    return failed?1:0;
}
}
