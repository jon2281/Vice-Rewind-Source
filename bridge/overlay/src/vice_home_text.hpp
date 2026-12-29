#pragma once



#include <string>
#include <string_view>
#include <cstddef>
#include <cstdint>
namespace vicebubble {
inline std::string clean(std::string_view in, size_t cap){
    // Keep the original UTF-8 codepoints intact. Strip game formatting and
    // control sequences from untrusted Windows player metadata.
    std::string out;
    size_t count=0;
    bool space=false;
    for(size_t at=0;at<in.size();){
        const auto c=static_cast<unsigned char>(in[at]);
        if(c<=32 || c==127 || c=='~' || c=='<' || c=='>'){space=true;++at;continue;}
        const size_t n=c<128 ? 1 : c>=194 && c<224 ? 2 : c>=224 && c<240 ? 3 : c>=240 && c<=244 ? 4 : 0;
        if(!n || at+n>in.size()){++at;continue;}
        bool ok=true;
        for(size_t j=1;j<n;++j)ok&=(in[at+j]&0xc0)==0x80;
        if(!ok){++at;continue;}
        auto d=n>1?static_cast<unsigned char>(in[at+1]):0;
        if((c==224 && d<160)||(c==237 && d>159)||(c==240 && d<144)||(c==244 && d>143)||
           (c==194 && d<160)||(c==226 && d==128 && static_cast<unsigned char>(in[at+2])>=139 &&
            static_cast<unsigned char>(in[at+2])<=174)){at+=n;continue;}
        if(count+1+(space&&!out.empty())>cap){out+="…";break;}
        if(space&&!out.empty()){out+=' ';++count;}
        space=false;
        out.append(in.substr(at,n));++count;at+=n;
    }
    return out;
}
} // namespace vicebubble
