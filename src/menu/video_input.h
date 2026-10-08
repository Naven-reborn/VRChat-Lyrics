#pragma once
#include "menu.h"
#include <cstring>
#include <string>

namespace menu {
enum class VideoPasteResult { Applied, Empty, TooLong, Busy };

inline void InvalidateVideoInput(State& s) {
    s.video_input_changed=true;
    s.video_result={};
    s.video_result_url[0]=s.video_result_title[0]=s.video_result_meta[0]=s.video_error[0]=0;
    s.video_status=0;
    s.video_page_index=s.video_quality_index=s.video_stream_index=0;
    s.video_parse_request=s.video_copy_request=s.video_copy_source_request=false;
    s.video_copy_toast_sec=0.f;
    s.bili_reparse_hint=false;
}

// Consumes UTF-8 text supplied by ImGui's platform clipboard adapter. Never
// submits a request, silently truncates a URL, or destroys input on failure.
inline VideoPasteResult PasteVideoInput(State& s,const char* clipboard) {
    if(s.video_status==1)return VideoPasteResult::Busy;
    if(!clipboard || !*clipboard)return VideoPasteResult::Empty;
    const size_t length=strnlen_s(clipboard,8193);
    if(length>8192)return VideoPasteResult::TooLong;
    std::string value(clipboard,length);
    if(value.compare(0,3,"\xEF\xBB\xBF")==0)value.erase(0,3);
    const size_t start=value.find_first_not_of(" \t\r\n\v\f");
    if(start==std::string::npos)return VideoPasteResult::Empty;
    value=value.substr(start,value.find_last_not_of(" \t\r\n\v\f")-start+1);
    for(char& c:value)if(c=='\r'||c=='\n'||c=='\t'||c=='\v'||c=='\f')c=' ';
    if(value.size()>=sizeof(s.video_input))return VideoPasteResult::TooLong;
    if(value!=s.video_input){
        std::memcpy(s.video_input,value.c_str(),value.size()+1);
        InvalidateVideoInput(s);
    }
    return VideoPasteResult::Applied;
}
}
