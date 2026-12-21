#include "account.h"
#include "../net/winhttp_client.h"
#include "json.hpp"
#include <Windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <winhttp.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#pragma comment(lib,"bcrypt.lib")
#pragma comment(lib,"crypt32.lib")
#pragma comment(lib,"winhttp.lib")

namespace bilibili {
using Json=nlohmann::json;
static const char kEntropy[]="vrc-lyrics/bilibili-account/v1";

static std::string Str(const Json& j,const char* key) {
    auto p=j.find(key);return p!=j.end() && p->is_string()?p->get<std::string>():std::string();
}
static int64_t Num(const Json& j,const char* key,int64_t fallback=0) {
    auto p=j.find(key);return p!=j.end() && p->is_number_integer()?p->get<int64_t>():fallback;
}
static Json Object(const Json& j,const char* key) {
    auto p=j.find(key);return p!=j.end() && p->is_object()?*p:Json::object();
}
static bool Get(const std::string& url,const std::string& headers,const Transport& t,std::string& body,int& status) {
    return t.get?t.get(url,headers,body,status):net::HttpGet(url,headers,body,status);
}
static bool GetJson(const std::string& url,const std::string& headers,const Transport& t,Json& j,std::string& error) {
    std::string body;int status=0;
    if(!Get(url,headers,t,body,status)){error="网络请求失败（HTTP "+std::to_string(status)+"），请检查网络后重试。";return false;}
    j=Json::parse(body,nullptr,false);
    if(j.is_discarded() || !j.is_object()){error="Bilibili 接口没有返回有效数据。";return false;}
    return true;
}
// RFC 6265 cookie-octet only, so stored values can never inject header lines.
static bool CookieSafe(const std::string& v) {
    if(v.empty() || v.size()>2048)return false;
    for(unsigned char c:v)if(c<0x21 || c>0x7E || c==';' || c==',' || c=='"' || c=='\\')return false;
    return true;
}
// SESSDATA is the session itself; bili_jct (CSRF for sign-out) and the UID
// cookies are optional extras, but every stored value must be cookie-safe.
static bool Valid(const Account& a) {
    if(!CookieSafe(a.sessdata))return false;
    for(const std::string* v:{&a.bili_jct,&a.user_id,&a.user_id_md5})
        if(!v->empty() && !CookieSafe(*v))return false;
    return true;
}
static int64_t Digits(const std::string& s) {
    if(s.empty() || s.size()>18 || !std::all_of(s.begin(),s.end(),[](unsigned char c){return std::isdigit(c)!=0;}))return 0;
    return std::stoll(s);
}
static std::string Trim(const std::string& s) {
    const size_t a=s.find_first_not_of(" \t");
    return a==std::string::npos?std::string():s.substr(a,s.find_last_not_of(" \t")-a+1);
}
static std::string Lower(std::string s) {
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return (char)std::tolower(c);});
    return s;
}

std::string Account::CookieHeader() const {
    if(!LoggedIn())return {};
    std::string header="SESSDATA="+sessdata;
    if(!bili_jct.empty())header+="; bili_jct="+bili_jct;
    if(!user_id.empty())header+="; DedeUserID="+user_id;
    if(!user_id_md5.empty())header+="; DedeUserID__ckMd5="+user_id_md5;
    return header;
}

// Fills a credential only while it is still empty. Values keep their cookie
// encoding, as browsers store them; bare commas (SESSDATA separators) are escaped.
static void Take(Account& a,const std::string& name,std::string value) {
    for(size_t p=0;(p=value.find(',',p))!=std::string::npos;p+=3)value.replace(p,1,"%2C");
    std::string* slot=name=="SESSDATA"?&a.sessdata:name=="bili_jct"?&a.bili_jct:
        name=="DedeUserID"?&a.user_id:name=="DedeUserID__ckMd5"?&a.user_id_md5:nullptr;
    if(slot && slot->empty() && CookieSafe(value))*slot=std::move(value);
}

static int64_t HttpDateToUnix(const std::string& text) {
    SYSTEMTIME st{};FILETIME ft{};
    const std::wstring wide(text.begin(),text.end()); // HTTP dates are ASCII
    if(!WinHttpTimeToSystemTime(wide.c_str(),&st) || !SystemTimeToFileTime(&st,&ft))return 0;
    ULARGE_INTEGER t{};t.LowPart=ft.dwLowDateTime;t.HighPart=ft.dwHighDateTime;
    return (int64_t)(t.QuadPart/10000000ULL)-11644473600LL;
}

// "name=value; Path=/; Expires=..." -> credentials (+ SESSDATA expiry).
// Cookies that are already expired are deletions, never credentials.
static void FromSetCookies(const std::vector<std::string>& headers,Account& a) {
    const int64_t now=std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    for(const auto& header:headers){
        const size_t semi=header.find(';');
        const std::string pair=header.substr(0,semi);
        const size_t eq=pair.find('=');
        if(eq==std::string::npos)continue;
        int64_t expires=0;bool max_age=false;
        for(size_t start=semi==std::string::npos?header.size():semi+1;start<header.size();){
            const size_t end=std::min(header.find(';',start),header.size());
            const std::string attr=header.substr(start,end-start);
            start=end+1;
            const size_t aeq=attr.find('=');
            if(aeq==std::string::npos)continue;
            const std::string key=Lower(Trim(attr.substr(0,aeq))),value=Trim(attr.substr(aeq+1));
            if(key=="max-age"){ // takes precedence over Expires (RFC 6265)
                max_age=true;
                expires=value.rfind('-',0)==0 || value=="0"?now:now+Digits(value);
            }else if(key=="expires" && !max_age)expires=HttpDateToUnix(value);
        }
        if(expires!=0 && expires<=now)continue;
        const std::string name=Trim(pair.substr(0,eq));
        const bool fresh=name=="SESSDATA" && a.sessdata.empty();
        Take(a,name,Trim(pair.substr(eq+1)));
        if(fresh && !a.sessdata.empty())a.expires=expires;
    }
}

// Older poll format: the cookies sit in the crossDomain URL's query string.
static void FromLoginUrl(const std::string& url,Account& a) {
    const size_t q=url.find('?');
    if(q==std::string::npos)return;
    const size_t hash=url.find('#',q);
    const std::string query=url.substr(q+1,hash==std::string::npos?std::string::npos:hash-q-1);
    for(size_t start=0;start<=query.size();){
        const size_t end=std::min(query.find('&',start),query.size());
        const std::string part=query.substr(start,end-start);
        start=end+1;
        const size_t eq=part.find('=');
        if(eq==std::string::npos)continue;
        const std::string key=part.substr(0,eq);
        if(key=="Expires"){if(a.expires==0)a.expires=Digits(part.substr(eq+1));}
        else Take(a,key,part.substr(eq+1));
    }
}

static bool BiliDomain(const std::string& url) {
    if(url.rfind("https://",0)!=0)return false;
    const std::string host=Lower(url.substr(8,url.find_first_of("/:?#",8)-8));
    for(const std::string base:{"bilibili.com","biligame.com"})
        if(host==base || (host.size()>base.size() && host.compare(host.size()-base.size()-1,std::string::npos,"."+base)==0))return true;
    return false;
}

// Current crossDomain ticket link: following it (Bilibili / biligame hosts only)
// answers with the session cookies as Set-Cookie headers along the redirects.
static void FollowCrossDomain(std::string url,const Transport& t,Account& a) {
    std::string headers=RequestHeaders();
    const size_t accept=headers.find("Accept: application/json");
    if(accept!=std::string::npos)headers.replace(accept,24,"Accept: */*");
    for(int hop=0;hop<5 && a.sessdata.empty() && BiliDomain(url);++hop){
        std::string body,location;int status=0;std::vector<std::string> cookies;
        const bool ok=t.raw?t.raw(url,headers,body,status,cookies,location):
            net::HttpGetRaw(url,headers,body,status,cookies,location);
        if(!ok)return;
        FromSetCookies(cookies,a);
        if(status<300 || status>=400 || location.empty())return;
        if(location.rfind("//",0)==0)location="https:"+location;
        else if(location.rfind("/",0)==0)location=url.substr(0,url.find('/',8))+location;
        url=location;
    }
}

bool AccountFromLoginUrl(const std::string& url,Account& account) {
    Account a;
    FromLoginUrl(url,a);
    if(!Valid(a))return false;
    a.mid=Digits(a.user_id);
    account=std::move(a);
    return true;
}

bool QrGenerate(QrTicket& ticket,std::string& error,const Transport& t) {
    try {
        Json j;
        if(!GetJson("https://passport.bilibili.com/x/passport-login/web/qrcode/generate",RequestHeaders(),t,j,error))return false;
        if(Num(j,"code",-1)!=0){error="获取二维码失败："+Str(j,"message");return false;}
        const Json data=Object(j,"data");
        ticket.url=Str(data,"url");ticket.key=Str(data,"qrcode_key");
        const bool key_ok=!ticket.key.empty() && ticket.key.size()<=64 &&
            std::all_of(ticket.key.begin(),ticket.key.end(),[](unsigned char c){return std::isalnum(c)!=0;});
        if(!key_ok || ticket.url.rfind("https://",0)!=0 || ticket.url.size()>512){error="登录接口返回的二维码无效。";return false;}
        return true;
    } catch(const std::exception&) {error="登录接口数据格式错误。";return false;}
}

QrPollResult QrPoll(const std::string& key,const Transport& t) {
    QrPollResult result;
    try {
        // Raw GET: since 2026-08 a confirmed login delivers its cookies only as
        // Set-Cookie headers of this response, and the key is spent afterwards.
        const std::string url="https://passport.bilibili.com/x/passport-login/web/qrcode/poll?qrcode_key="+key;
        std::string body,location;int status=0;std::vector<std::string> cookies;
        const bool ok=t.raw?t.raw(url,RequestHeaders(),body,status,cookies,location):
            net::HttpGetRaw(url,RequestHeaders(),body,status,cookies,location);
        if(!ok || status<200 || status>=300){
            result.message="网络请求失败（HTTP "+std::to_string(status)+"），请检查网络后重试。";return result;
        }
        const Json j=Json::parse(body,nullptr,false);
        if(j.is_discarded() || !j.is_object()){result.message="Bilibili 接口没有返回有效数据。";return result;}
        if(Num(j,"code",-1)!=0){result.message="查询登录状态失败："+Str(j,"message");return result;}
        const Json data=Object(j,"data");
        switch(Num(data,"code",-1)) {
            case 0: {
                Account a;
                FromSetCookies(cookies,a);                        // current format
                FromLoginUrl(Str(data,"url"),a);                  // older format
                if(a.sessdata.empty())FollowCrossDomain(Str(data,"url"),t,a); // ticket link
                if(Valid(a)){
                    a.mid=Digits(a.user_id);
                    result.account=std::move(a);
                    result.status=QrStatus::Confirmed;
                    break;
                }
                // Diagnostics name what arrived, never values.
                std::string names;
                for(const auto& header:cookies){
                    const std::string name=Trim(header.substr(0,header.find('=')));
                    if(!name.empty() && names.find(name)==std::string::npos)names+=(names.empty()?"":"、")+name;
                }
                const std::string link=Str(data,"url");
                result.fatal=true;
                result.message="已确认登录，但没有收到 SESSDATA（响应 Cookie："+(names.empty()?std::string("无"):names)+
                    "；链接："+(link.find("ticket=")!=std::string::npos?"ticket":link.empty()?"无":"其他")+"），请刷新二维码重试。";
                break;
            }
            case 86101: result.status=QrStatus::Waiting; break;
            case 86090: result.status=QrStatus::Scanned; break;
            case 86038: result.status=QrStatus::Expired; break;
            default: result.message="登录失败："+Str(data,"message"); break;
        }
    } catch(const std::exception&) {result={};result.message="登录接口数据格式错误。";}
    return result;
}

ProfileStatus FetchProfile(Account& account,std::string& error,const Transport& t) {
    if(!account.LoggedIn()){error="未登录。";return ProfileStatus::LoggedOut;}
    try {
        Json j;
        if(!GetJson("https://api.bilibili.com/x/web-interface/nav",RequestHeaders(account.CookieHeader()),t,j,error))
            return ProfileStatus::Failed;
        const Json data=Object(j,"data");
        const int64_t code=Num(j,"code",-1);
        if(code==-101 || (code==0 && !data.value("isLogin",false))){error="登录已失效，请重新扫码登录。";return ProfileStatus::LoggedOut;}
        if(code!=0){error="获取账号信息失败："+Str(j,"message");return ProfileStatus::Failed;}
        account.mid=Num(data,"mid",account.mid);
        account.name=Str(data,"uname");
        account.face=Str(data,"face");
        account.level=(int)Num(Object(data,"level_info"),"current_level");
        account.vip=Num(data,"vipStatus")==1;
        account.vip_type=(int)Num(data,"vipType");
        account.vip_label=account.vip?Str(Object(data,"vip_label"),"text"):std::string();
        if(account.vip && account.vip_label.empty())account.vip_label="大会员";
        return ProfileStatus::Ok;
    } catch(const std::exception&) {error="账号信息格式错误。";return ProfileStatus::Failed;}
}

bool Logout(const Account& account,const Transport& t) {
    if(!account.LoggedIn())return true;
    if(account.bili_jct.empty())return false; // no CSRF token: local sign-out only
    const std::string url="https://passport.bilibili.com/login/exit/v2";
    const std::string headers=RequestHeaders(account.CookieHeader())+"Content-Type: application/x-www-form-urlencoded\r\n";
    const std::string body="biliCSRF="+account.bili_jct; // cookie-safe, needs no form escaping
    std::string response;int status=0;
    const bool ok=t.post?t.post(url,headers,body,response,status):net::HttpPost(url,headers,body,response,status,8000);
    const Json j=Json::parse(response,nullptr,false);
    return ok && j.is_object() && Num(j,"code",-1)==0;
}

bool FetchAvatar(const Account& account,std::vector<uint8_t>& bytes,const Transport& t) {
    bytes.clear();
    std::string url=account.face;
    if(url.rfind("http://",0)==0)url.replace(0,4,"https");
    else if(url.rfind("//",0)==0)url="https:"+url;
    if(url.rfind("https://",0)!=0 || url.size()>1024)return false;
    // Profile fields are remote data: only fetch from Bilibili's image CDN.
    std::string host=url.substr(8,url.find_first_of("/:?#",8)-8);
    std::transform(host.begin(),host.end(),host.begin(),[](unsigned char c){return (char)std::tolower(c);});
    if(host.size()<=10 || host.compare(host.size()-10,10,".hdslb.com")!=0)return false;
    if(url.find_first_of("@?#")==std::string::npos)url+="@96w_96h_1c.jpg";
    std::string body;int status=0;
    if(!Get(url,RequestHeaders(),t,body,status) || body.size()<16 || body.size()>4*1024*1024)return false;
    bytes.assign(body.begin(),body.end());
    return true;
}

// ---- Storage: envelope encryption ----
// File = "VLBA" | version | u32 key_len | DPAPI(random AES key) | nonce[12] | tag[16] | ciphertext
// The account JSON is sealed with AES-256-GCM under a fresh random key per save;
// that key is wrapped by DPAPI, so only this Windows user on this machine can
// unwrap it, and any modification fails the GCM tag check.
static const uint8_t kMagic[5]={'V','L','B','A',2};
constexpr size_t kKeySize=32, kNonceSize=12, kTagSize=16;

static bool RandomBytes(uint8_t* p,size_t n) {
    return BCRYPT_SUCCESS(BCryptGenRandom(nullptr,p,(ULONG)n,BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}
static bool AesGcm(bool encrypt,const uint8_t* key,const uint8_t* nonce,const uint8_t* in,size_t n,uint8_t* out,uint8_t* tag) {
    BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_KEY_HANDLE handle=nullptr;
    bool ok=false;
    if(BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg,BCRYPT_AES_ALGORITHM,nullptr,0)) &&
       BCRYPT_SUCCESS(BCryptSetProperty(alg,BCRYPT_CHAINING_MODE,(PUCHAR)BCRYPT_CHAIN_MODE_GCM,sizeof(BCRYPT_CHAIN_MODE_GCM),0)) &&
       BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(alg,&handle,nullptr,0,(PUCHAR)key,(ULONG)kKeySize,0))) {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce=(PUCHAR)nonce;info.cbNonce=(ULONG)kNonceSize;
        info.pbAuthData=(PUCHAR)kMagic;info.cbAuthData=(ULONG)sizeof(kMagic); // binds format/version
        info.pbTag=tag;info.cbTag=(ULONG)kTagSize;
        ULONG written=0;
        const NTSTATUS status=encrypt?
            BCryptEncrypt(handle,(PUCHAR)in,(ULONG)n,&info,nullptr,0,out,(ULONG)n,&written,0):
            BCryptDecrypt(handle,(PUCHAR)in,(ULONG)n,&info,nullptr,0,out,(ULONG)n,&written,0);
        ok=BCRYPT_SUCCESS(status) && written==n;
    }
    if(handle)BCryptDestroyKey(handle);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}

bool SaveAccount(const std::filesystem::path& file,const Account& account) {
    if(!account.LoggedIn() || !Valid(account))return false;
    Json j;
    j["SESSDATA"]=account.sessdata;j["bili_jct"]=account.bili_jct;
    j["DedeUserID"]=account.user_id;j["DedeUserID__ckMd5"]=account.user_id_md5;
    j["expires"]=account.expires;j["mid"]=account.mid;
    j["name"]=account.name;j["face"]=account.face;j["level"]=account.level;
    j["vip"]=account.vip;j["vip_type"]=account.vip_type;j["vip_label"]=account.vip_label;
    std::string plain=j.dump(-1,' ',false,Json::error_handler_t::replace);

    uint8_t key[kKeySize],nonce[kNonceSize],tag[kTagSize];
    std::vector<uint8_t> sealed(plain.size());
    bool ok=RandomBytes(key,sizeof(key)) && RandomBytes(nonce,sizeof(nonce)) &&
        AesGcm(true,key,nonce,(const uint8_t*)plain.data(),plain.size(),sealed.data(),tag);
    SecureZeroMemory(plain.data(),plain.size());
    DATA_BLOB key_in{(DWORD)sizeof(key),key},entropy{(DWORD)(sizeof(kEntropy)-1),(BYTE*)kEntropy},wrapped{};
    ok=ok && CryptProtectData(&key_in,L"VRC Lyrics Bilibili login",&entropy,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&wrapped);
    SecureZeroMemory(key,sizeof(key));
    if(!ok)return false;

    std::vector<uint8_t> blob(kMagic,kMagic+sizeof(kMagic));
    for(int i=0;i<4;++i)blob.push_back((uint8_t)(wrapped.cbData>>(8*i)));
    blob.insert(blob.end(),wrapped.pbData,wrapped.pbData+wrapped.cbData);
    LocalFree(wrapped.pbData);
    blob.insert(blob.end(),nonce,nonce+sizeof(nonce));
    blob.insert(blob.end(),tag,tag+sizeof(tag));
    blob.insert(blob.end(),sealed.begin(),sealed.end());

    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(),ec);
    auto tmp=file;tmp+=L".tmp";
    bool written=false;
    {
        std::ofstream f(tmp,std::ios::binary|std::ios::trunc);
        if(f){f.write((const char*)blob.data(),(std::streamsize)blob.size());written=f.good();}
    }
    if(!written){std::filesystem::remove(tmp,ec);return false;}
    std::filesystem::rename(tmp,file,ec);
    return !ec;
}

bool LoadAccount(const std::filesystem::path& file,Account& account) {
    std::ifstream f(file,std::ios::binary);
    if(!f)return false;
    const std::vector<uint8_t> blob((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
    if(blob.size()<sizeof(kMagic)+4 || blob.size()>64*1024 || !std::equal(kMagic,kMagic+sizeof(kMagic),blob.begin()))return false;
    size_t pos=sizeof(kMagic);
    uint32_t wrapped_size=0;
    for(int i=0;i<4;++i)wrapped_size|=(uint32_t)blob[pos+i]<<(8*i);
    pos+=4;
    if(wrapped_size==0 || blob.size()-pos<(size_t)wrapped_size+kNonceSize+kTagSize+1)return false;
    DATA_BLOB wrapped{wrapped_size,(BYTE*)blob.data()+pos},entropy{(DWORD)(sizeof(kEntropy)-1),(BYTE*)kEntropy},key{};
    if(!CryptUnprotectData(&wrapped,nullptr,&entropy,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&key))return false;
    pos+=wrapped_size;
    const uint8_t* nonce=blob.data()+pos;
    uint8_t tag[kTagSize];
    std::memcpy(tag,blob.data()+pos+kNonceSize,kTagSize);
    pos+=kNonceSize+kTagSize;
    std::string plain(blob.size()-pos,'\0');
    const bool opened=key.cbData==kKeySize &&
        AesGcm(false,key.pbData,nonce,blob.data()+pos,plain.size(),(uint8_t*)plain.data(),tag);
    SecureZeroMemory(key.pbData,key.cbData);
    LocalFree(key.pbData);
    if(!opened){SecureZeroMemory(plain.data(),plain.size());return false;}
    const Json j=Json::parse(plain,nullptr,false);
    SecureZeroMemory(plain.data(),plain.size());
    if(!j.is_object())return false;
    Account a;
    a.sessdata=Str(j,"SESSDATA");a.bili_jct=Str(j,"bili_jct");
    a.user_id=Str(j,"DedeUserID");a.user_id_md5=Str(j,"DedeUserID__ckMd5");
    a.expires=Num(j,"expires");a.mid=Num(j,"mid");
    a.name=Str(j,"name");a.face=Str(j,"face");a.level=(int)Num(j,"level");
    const auto vip=j.find("vip");
    a.vip=vip!=j.end() && vip->is_boolean() && vip->get<bool>();
    a.vip_type=(int)Num(j,"vip_type");a.vip_label=Str(j,"vip_label");
    if(!Valid(a))return false;
    account=std::move(a);
    return true;
}

void DeleteAccount(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::remove(file,ec);
    auto tmp=file;tmp+=L".tmp";
    std::filesystem::remove(tmp,ec);
}
}
