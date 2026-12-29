#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include "vice_phone_draw.hpp"
#include <cstring>
#include <vector>
#pragma comment(lib, "gdiplus.lib")

namespace vicephone {
namespace handset_detail {
namespace gp = Gdiplus;
struct Palette {
    unsigned paper,ink,muted,accent,rule,heart;
};
constexpr Palette daylight{0xf8f5ef,0x21242e,0x5b606b,0x255ec8,0xd9d6ce,0xc42159};
constexpr Palette afterDark{0x0b1327,0xf0faff,0xb2c4da,0x51f6e3,0x334362,0xff6098};
constexpr int width=690,height=1206,side=478,artX=(width-side)/2,artY=126;

// GDI+ stores ARGB as BGRA bytes. Swap R/B in the drawing colors instead of
// shuffling every pixel each second. The source cover also has RGBA byte order.
inline gp::Color rgb(unsigned c, BYTE alpha=255){
    return gp::Color(alpha,BYTE(c),BYTE(c>>8),BYTE(c>>16));
}
inline std::wstring utf(std::string_view s){
    auto n=std::min(s.size(),size_t(1024));
    while(n && n<s.size() && (static_cast<unsigned char>(s[n])&0xc0)==0x80)--n;
    wchar_t buf[1025];
    int len=MultiByteToWideChar(CP_UTF8,0,s.data(),int(n),buf,1024);
    for(int i=0;i<len;++i)if(buf[i]<32 || buf[i]==0x2028 || buf[i]==0x2029)buf[i]=L' ';
    if(n<s.size())buf[len++]=L'\u2026';
    return std::wstring(buf,len);
}
struct Page {
    gp::Graphics g;
    bool valid=true;
    const Palette& colors;
    explicit Page(gp::Bitmap& bmp,const Palette& pal=daylight):g(&bmp),colors(pal){
        check(g.GetLastStatus());
        check(g.SetPageUnit(gp::UnitPixel));
        check(g.SetSmoothingMode(gp::SmoothingModeAntiAlias));
        check(g.SetTextRenderingHint(gp::TextRenderingHintAntiAliasGridFit));
    }
    void check(gp::Status s){if(s!=gp::Ok)valid=false;}
    void line(float x,float y,float u,float v,float weight,unsigned c,BYTE a=255){
        gp::Pen p(rgb(c,a),weight);
        p.SetLineCap(gp::LineCapRound,gp::LineCapRound,gp::DashCapRound);
        check(g.DrawLine(&p,x,y,u,v));
    }
    void disc(float x,float y,float radius,unsigned c){
        gp::SolidBrush b(rgb(c));
        check(g.FillEllipse(&b,x-radius,y-radius,radius*2,radius*2));
    }
    void ring(float x,float y,float r,float thickness,unsigned c,BYTE alpha=255){
        gp::Pen pen(rgb(c,alpha),thickness);
        check(g.DrawEllipse(&pen,x-r,y-r,2*r,2*r));
    }
    void arc(float x,float y,float r,float thickness,float angle,float length,unsigned c){
        gp::Pen p(rgb(c),thickness);
        p.SetLineCap(gp::LineCapRound,gp::LineCapRound,gp::DashCapRound);
        check(g.DrawArc(&p,x-r,y-r,r*2,r*2,angle,length));
    }
    // A tiny version of the original station mark, drawn with the rest of the header.
    void record(float x,float y){
        disc(x,y,30,0x071125);
        arc(x,y,28,4,119,170,0x51f6e3);
        arc(x,y,28,4,-53,154,0xff548d);
        ring(x,y,22,1.7f,0x225069);
        arc(x,y,22,2.5f,194,48,0x51f6e3);
        arc(x,y,22,2.5f,21,49,0xff548d);
        gp::LinearGradientBrush label(gp::RectF(x-18,y-18,36,36),rgb(0xffba54),
                                      rgb(0xff287a),gp::LinearGradientModeVertical);
        check(g.FillEllipse(&label,x-18,y-18,36.f,36.f));
        for(int i=0;i<4;++i)line(x-17,y+3+i*4,x+17,y+3+i*4,1.7f,0x071125);
        const gp::PointF mark[]={{x-11,y-9},{x-4,y-9},{x+.5f,y+1},{x+9,y-13},
                                 {x+16,y-13},{x+2,y+10},{x-4,y+10}};
        gp::SolidBrush white(rgb(0xf4fcff));
        gp::Pen edge(rgb(0x071125),3);
        check(g.DrawPolygon(&edge,mark,7));
        check(g.FillPolygon(&white,mark,7));
    }
    void backdrop(){
        const gp::Rect canvas(-1,-1,width+2,height+2);
        gp::LinearGradientBrush base(canvas,rgb(0x113749),rgb(0x0e1027),
                                      gp::LinearGradientModeForwardDiagonal);
        check(g.FillRectangle(&base,canvas));
        // Only the two narrow bands either side of the cover show record grooves.
        for(int i=0;i<9;++i) {
            const float r=254+i*14.f;
            arc(345,365,r,1.2f,143,74,0x214054);
            arc(345,365,r,1.2f,-37,74,0x2f3655);
        }
        arc(345,365,282,4.5f,179,29,0x42dccc);
        arc(345,365,268,2.f,184,19,0x308e90);
        arc(345,365,282,4.5f,4,26,0xff477f);
        arc(345,365,268,2.f,8,14,0xa64d82);
        gp::Pen frame(rgb(0x354963),2);
        check(g.DrawRectangle(&frame,artX-1,artY-1,side+2,side+2));
        record(67,53);
    }
    void text(float x,float y,float w,float size,unsigned color,std::string_view str,
              bool bold=false,gp::StringAlignment align=gp::StringAlignmentCenter,
              gp::StringTrimming trim=gp::StringTrimmingEllipsisCharacter){
        if(str.empty())return;
        const auto s=utf(str);
        gp::StringFormat fmt;
        fmt.SetFormatFlags(gp::StringFormatFlagsNoWrap);
        fmt.SetTrimming(trim);
        fmt.SetAlignment(align);
        fmt.SetLineAlignment(gp::StringAlignmentCenter);
        const bool symbol=std::any_of(s.begin(),s.end(),[](wchar_t c){return c>=0xd83c && c<=0xd83e;});
        const auto face=symbol?L"Segoe UI Emoji":L"Segoe UI";
        const auto weight=(bold&&!symbol)?gp::FontStyleBold:gp::FontStyleRegular;
        // Let ordinary full-length titles fit before resorting to ellipses.
        if(size>40){
            gp::Font probe(face,size,weight,gp::UnitPixel);
            gp::RectF m{};
            if(g.MeasureString(s.data(),int(s.size()),&probe,gp::PointF(0,0),&m)==gp::Ok &&
               m.Width>w-4)size=std::max(36.f,std::floor(size*(w-9)/m.Width));
        }
        gp::Font f(face,size,weight,gp::UnitPixel);
        const gp::RectF bounds(x,y-size*.83f,w,size*1.66f);
        gp::SolidBrush b(rgb(color));
        check(g.DrawString(s.data(),int(s.size()),&f,bounds,&fmt,&b));
    }
    void triangle(float x,float y,float half,int dir,unsigned c){
        gp::SolidBrush b(rgb(c));
        const auto dx=dir*half*.82f;
        const gp::PointF points[]={{x-dx,y-half},{x+dx,y},{x-dx,y+half}};
        check(g.FillPolygon(&b,points,3));
    }
    // Original fallback sleeve. The lit label sits at the horizon of a vinyl record.
    void sunset(){
        constexpr int m=side/2;
        const gp::Rect bounds(0,0,side,side);
        gp::LinearGradientBrush sky(bounds,rgb(0x172649),rgb(0xf77769),gp::LinearGradientModeVertical);
        check(g.FillRectangle(&sky,bounds));
        gp::SolidBrush water(rgb(0x1d2445));
        check(g.FillRectangle(&water,0,m,side,m));
        for(int i=0;i<25;++i){
            const float y=m+7.f+i*9.f;
            line(0,y,side,y,i%3?1.f:2.f,i%2?0x7279b9:0xfe8f82,BYTE(130-4*i));
        }
        for(int i=1;i<57;++i)
            disc(float((i*193)%side),float(8+(i*i*47)%157),i%5?.85f:1.55f,0xffeee0);
        disc(m,m,205,0x101325);
        ring(m,m,205,2,0xf1aec0,122);
        for(int i=0;i<30;++i){
            const float r=98+3.3f*i;
            ring(m,m,r,1,0xa3b1d9,i%6==0?92:36);
        }
        for(int r=97;r<198;r+=2){
            gp::Pen p(rgb(0x6974ad,48),2);
            for(int a:{-63,117})check(g.DrawArc(&p,m-r,m-r,2*r,2*r,float(a),36.f));
        }
        ring(m,m,89,2,0x7789bf,180);
        gp::LinearGradientBrush sunset(gp::Rect(m-82,m-82,164,164),
                rgb(0xffcf76),rgb(0xff4c72),gp::LinearGradientModeVertical);
        check(g.FillEllipse(&sunset,m-82,m-82,164,164));
        for(int i=1;i<=7;++i){
            const float y=m+10.f*i;
            const float reach=std::sqrt(82.f*82.f-100.f*i*i);
            line(m-reach,y,m+reach,y,1.6f+i*.95f,0x101325);
        }
        disc(m,m,12,0x101325);disc(m,m,5,0xffdcac);
    }
    void badge(float x,float y,char key,bool xbox){
        const auto& [paper,ink,muted,blue,rule,heart]=colors;
        disc(x,y,21,ink);
        if(xbox){
            text(x-21,y-1,42,26,paper,std::string_view(&key,1),true);
        }else if(key=='B')ring(x,y,10,3,paper);
        else if(key=='X'){
            gp::Pen p(rgb(paper),3);
            check(g.DrawRectangle(&p,x-9,y-9,18.f,18.f));
        }else{
            line(x-8,y-8,x+8,y+8,3,paper);line(x-8,y+8,x+8,y-8,3,paper);
        }
    }
    void pad(float x,float y,int dir){
        // Show an actual d-pad. The arrow highlights the direction to press.
        auto rect=[&](float l,float t,float w,float h,unsigned color){
            gp::SolidBrush b(rgb(color));check(g.FillRectangle(&b,l,t,w,h));
        };
        rect(x-21,y-8,42,16,colors.ink);
        rect(x-8,y-21,16,42,colors.ink);
        line(x-5,y+7*dir,x,y+13*dir,3.4f,colors.paper);
        line(x+5,y+7*dir,x,y+13*dir,3.4f,colors.paper);
        line(x,y-5*dir,x,y+11*dir,3.4f,colors.paper);
    }
    void rightPad(float x,float y){
        gp::SolidBrush b(rgb(colors.ink));
        check(g.FillRectangle(&b,x-21,y-8,42.f,16.f));
        check(g.FillRectangle(&b,x-8,y-21,16.f,42.f));
        line(x+7,y-5,x+13,y,3.4f,colors.paper);
        line(x+7,y+5,x+13,y,3.4f,colors.paper);
        line(x-6,y,x+11,y,3.4f,colors.paper);
    }
    void heart(float x,float y,const View& v){
        gp::GraphicsPath path;
        path.AddBezier(x,y+15,x-35,y-7,x-10,y-23,x,y-10);
        path.AddBezier(x,y-10,x+10,y-23,x+35,y-7,x,y+15);
        path.CloseFigure();
        if(v.liking){
            for(int i=-1;i<=1;++i)disc(x+i*11,y,3.5f,colors.heart);
        }else if(v.liked){
            gp::SolidBrush fill(rgb(colors.heart));
            check(g.FillPath(&fill,&path));
        }else{
            gp::Pen p(rgb(colors.heart),3.2f);
            check(g.DrawPath(&p,&path));
        }
    }
    void controls(const View& v){
        const auto& [paper,ink,muted,accent,rule,pink]=colors;
        const float y=924.f,center=width*.5f;
        const float prompts=y+86;
        for(int dir:{-1,1}){
            const auto x=center+dir*202;
            triangle(x-dir*4,y,22,dir,ink);
            line(x+dir*20,y-19,x+dir*20,y+19,6,ink);
            text(x-62,prompts,124,29,ink,
                v.xbox?(dir<0?"LB":"RB"):(dir<0?"L1":"R1"),true);
        }
        disc(center,y,54,v.sunset?accent:ink);
        if(v.playing){
            line(center-10,y-15,center-10,y+15,10,paper);
            line(center+10,y-15,center+10,y+15,10,paper);
        }else triangle(center+5,y,23,1,paper);
        badge(center,prompts,'A',v.xbox);
        line(44,1050.f,646,1050.f,2,rule);
        const float row=1093.f;
        badge(65,row,'X',v.xbox);
        text(97,row-2,236,31,ink,"Switch player",false,gp::StringAlignmentNear);
        if(v.likeAvailable){
            rightPad(361,row);heart(413,row,v);
            text(445,row-2,234,30,ink,v.liking?"Saving":v.liked?"Saved on PC":"Save on PC",false,gp::StringAlignmentNear);
        }
        pad(65,1158,-1);
        text(97,1156,169,30,ink,"Controls",false,gp::StringAlignmentNear);
        pad(298,1158,+1);
        text(330,1156,147,30,ink,"Theme",false,gp::StringAlignmentNear);
        badge(519,1158,'B',v.xbox);
        text(551,1156,126,30,ink,"Back",false,gp::StringAlignmentNear);
    }
    void options(const View& v){
        const auto& [paper,ink,muted,accent,rule,pink]=colors;
        const auto left=gp::StringAlignmentNear,right=gp::StringAlignmentFar;
        text(43,157,602,49,ink,"Player controls",true,left);
        text(45,219,600,31,muted,v.title.empty()?"Start a song in your player":std::string_view(v.title),false,left);
        const auto status=[&](bool web){
            const bool current=web==v.youtube;
            if(current && !v.title.empty())return "Selected";
            if(v.players<0)return current?"Selected":"Checking";
            return (v.players&(web?2:1))?(current?"Selected":"Ready"):(current?"Selected":"Open app");
        };
        const auto row=[&](Row index,std::string_view name,std::string_view state){
            float y=293+int(index)*74.f;
            bool sel=index==v.row;
            if(sel){
                line(78,y,612,y,65,accent,37);
                line(55,y-16,55,y+16,6,accent);
            }
            text(80,y-2,342,34,sel?accent:ink,name,sel,left);
            text(414,y-1,201,29,sel?accent:muted,state,sel,right);
        };
        row(Row::spotify,"Spotify",status(false));
        row(Row::youtube,"YouTube Music",status(true));
        row(Row::transport,v.playing?"Pause":"Play",v.xbox?"A":"Cross");
        row(Row::previous,"Previous track",v.xbox?"LB":"L1");
        row(Row::next,"Next track",v.xbox?"RB":"R1");
        row(Row::shuffle,"Shuffle",v.shuffle<0?"Use player":v.shuffle?"On":"Off");
        row(Row::repeat,"Repeat song",v.repeat?"On":"Off");
        row(Row::theme,"Theme",v.sunset?"Sunset":"White");
        row(Row::saved,"Saved on PC",v.libraryReady?std::to_string(v.total):"Unavailable");
        row(Row::exportPage,"Export playlists","HTML");
        line(44,1013,646,1013,2,rule);
        const auto hint=v.row==Row::saved?"Browse favorites and three mixes":
                  v.row==Row::exportPage?"Update your local song search page":
                  v.row==Row::shuffle && v.shuffle<0?"Set shuffle in your music app":
                  v.row==Row::spotify || v.row==Row::youtube?"Play a song in the app to connect":
                  v.row==Row::repeat?"Uses your Custom Radio repeat count":"Choose a control";
        text(32,1060,626,29,accent,v.note.empty()?std::string_view(hint):std::string_view(v.note),true);
        pad(62,1147,-1);pad(116,1147,+1);
        text(149,1146,120,30,ink,"Move",false,left);
        badge(300,1147,'A',v.xbox);
        text(333,1146,144,30,ink,"Select",false,left);
        badge(504,1147,'B',v.xbox);
        text(537,1146,125,30,ink,"Back",false,left);
    }
    void library(const View& v){
        const auto& [paper,ink,muted,accent,rule,pink]=colors;
        const auto left=gp::StringAlignmentNear,right=gp::StringAlignmentFar;
        const auto label=[](unsigned n)->std::string{
            return n?"Mix "+std::to_string(n):"Saved on PC";
        };
        const auto key=[&](float x,float y,char k,std::string_view title,float w){
            if(k=='Y' && !v.xbox){
                disc(x,y,21,ink);
                line(x,y-11,x+11,y+8,3,paper);
                line(x+11,y+8,x-11,y+8,3,paper);
                line(x-11,y+8,x,y-11,3,paper);
            }else badge(x,y,k,v.xbox);
            text(x+32,y-2,w,30,ink,title,false,left);
        };
        const auto direction=[&](float x,float y,int sign,std::string_view title){
            disc(x,y,21,ink);
            line(x-sign*10,y,x+sign*10,y,3,paper);
            line(x+sign*2,y-8,x+sign*10,y,3,paper);
            line(x+sign*2,y+8,x+sign*10,y,3,paper);
            text(x+32,y-2,216,30,ink,title,false,left);
        };
        const bool tracks=v.libraryReady && v.total>0 && v.index<v.total;
        const std::string count=std::to_string(v.total)+(v.total==1?" result":" results");
        const auto heading=label(v.playlist);
        text(40,151,392,46,ink,v.searching?"Search":heading,true,left);
        text(408,154,240,27,accent,v.searching?heading:
                (v.xbox?"LB / RB   Lists":"L1 / R1   Lists"),true,right);

        if(v.searching || !v.query.empty()){
            // Magnifier and query. Keep the end visible while typing a long search.
            ring(62,216,11,3,accent);
            line(70,224,81,235,3,accent);
            const auto query=v.query.size()>15?"..."+v.query.substr(v.query.size()-12):v.query;
            text(95,219,356,30,query.empty()?muted:ink,
                 query.empty()?"Song or artist":query,false,left);
            text(439,219,209,27,muted,count,false,right);
        }else{
            text(42,219,400,28,muted,v.playlist?"Local playlist":"All saved songs",false,left);
            text(412,219,236,28,accent,tracks?std::to_string(v.index+1)+" / "+std::to_string(v.total):
                 (v.libraryReady?"0 songs":"Unavailable"),true,right);
        }
        if(v.searching){
            constexpr std::string_view grid="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
            for(unsigned i=0;i<grid.size();++i){
                const float x=90.f+102*(i%6),y=324.f+101*(i/6);
                const bool active=i==v.cursor;
                if(active)disc(x,y,42,accent);
                else ring(x,y,41,2,rule);
                text(x-41,y-2,82,37,active?paper:ink,grid.substr(i,1),true);
            }
            text(34,933,622,29,accent,v.note.empty()?"D-pad to move":v.note,true);
            line(44,984,646,984,2,rule);
            key(65,1047,'A',"Type",214);
            key(387,1047,'X',"Erase",214);
            key(65,1133,'Y',"Results",214);
            key(387,1133,'B',"Cancel",214);
            return;
        }
        if(tracks){
            const size_t first=v.index-v.index%View::perPage;
            for(size_t i=0;i<View::perPage && i<v.total-first;++i){
                const auto& song=v.saved[i];
                const float y=316.f+119.f*float(i);
                const bool active=first+i==v.index;
                const auto focus=v.confirmRemove?pink:accent;
                if(active){
                    line(85,y,605,y,110,focus,34);
                    line(52,y-18,52,y+18,6,focus);
                }
                text(75,y-23,542,34,active?focus:ink,song.title,true,left);
                text(75,y+20,337,27,muted,song.artist,false,left);
                text(415,y+20,201,24,muted,song.youtube?"YouTube Music":"Spotify",true,right);
            }
        }else{
            ring(345,454,52,3,rule);
            for(int i=-2;i<=2;++i){
                const float h=26.f-std::abs(i)*9.f;
                line(345.f+i*12,454-h,345.f+i*12,454+h,6,accent);
            }
            text(30,568,630,37,ink,!v.libraryReady?"Local library unavailable":
                !v.query.empty()?"No matches":v.playlist?"This mix is empty":"No songs saved yet",true);
            text(36,631,618,28,muted,!v.libraryReady?"Check your files before restarting":
                !v.query.empty()?"Search again or erase the query":
                v.playlist?"Add songs from Saved on PC":"Save a track from the player");
        }
        line(44,868,646,868,2,rule);
        if(v.confirmRemove && tracks){
            text(31,925,628,33,pink,v.playlist?"Remove from "+heading+"?":"Remove this saved song?",true);
            const auto& item=v.saved[v.index%View::perPage];
            text(38,996,614,30,ink,item.title,false);
            key(65,1117,'A',"Remove",210);
            key(387,1117,'B',"Cancel",204);
            return;
        }
        text(30,916,630,28,accent,v.note.empty()?(tracks?"D-pad up / down to move":""):v.note,true);
        if(tracks && !v.playlist){
            direction(65,986,-1,"Target "+label(v.mix));
            const bool member=v.mix<v.members.size() && v.members[v.mix];
            if(member)text(360,984,285,30,accent,"In "+label(v.mix),true,left);
            else key(386,986,'X',"Add to "+label(v.mix),234);
        }
        if(tracks){
            direction(65,1056,+1,"Remove");
            if(v.canReplay)key(386,1056,'A',"Replay",225);
        }
        key(65,1141,'Y',"Search",210);
        key(386,1141,'B',"Back",206);
    }

    void display(const View& v){
        const auto& [paper,ink,muted,blue,rule,pink]=colors;
        constexpr int bars[]={16,33,49,26,14};
        if(!v.sunset)for(int i=0;i<5;++i)line(48.f+11*i,54-bars[i]*.5f,48.f+11*i,54+bars[i]*.5f,7,blue);
        text(109,51,229,39,ink,"Vice Air",true,gp::StringAlignmentNear);
        const std::string_view source=v.player.empty()?(v.youtube?"YouTube Music":"Spotify"):std::string_view(v.player);
        text(333,54,319,30,blue,source,true,gp::StringAlignmentFar);
        line(44,98,646,98,2,rule);
        if(v.library){library(v);return;}
        if(v.menu){options(v);return;}
        const std::string_view mode=v.mode.empty()?(v.playing?"PLAYING":"PAUSED"):std::string_view(v.mode);
        text(40,645,610,26,blue,v.note.empty()?mode:std::string_view(v.note),true);
        text(30,698,630,46,ink,v.title.empty()?"No track selected":std::string_view(v.title),true);
        text(36,752,618,34,muted,v.artist);
        const auto progress=std::isfinite(v.progress)?std::clamp(v.progress,0.f,1.f):0.f;
        const auto end=48+594*progress;
        line(48,808,642,808,7,rule);
        if(progress>0 && v.sunset){
            gp::LinearGradientBrush ramp(gp::PointF(42,808),gp::PointF(648,808),
                                          rgb(0xffba54),rgb(0xff2777));
            gp::Pen pen(&ramp,7);
            pen.SetLineCap(gp::LineCapRound,gp::LineCapRound,gp::DashCapRound);
            check(g.DrawLine(&pen,48.f,808.f,end,808.f));
        }else if(progress>0)line(48,808,end,808,7,blue);
        disc(end,808,11,v.sunset?pink:blue);
        auto clockTag=[](double n){
            const int sec=int(std::clamp(n,0.,359999.));
            char buf[16];
            std::snprintf(buf,sizeof(buf),"%d:%02d",sec/60,sec%60);
            return std::string(buf);
        };
        const bool validDuration=std::isfinite(v.duration)&&v.duration>0;
        const auto elapsed=std::isfinite(v.elapsed)?clockTag(validDuration?std::min(v.elapsed,v.duration):v.elapsed):"--:--";
        text(41,846,180,27,muted,elapsed,false,gp::StringAlignmentNear);
        text(469,846,180,27,muted,validDuration?clockTag(v.duration):"--:--",false,gp::StringAlignmentFar);
        controls(v);
    }
};
} // namespace handset_detail

// Own one instance on the raster worker. Construction and destruction must
// occur there, never in DllMain. Neither the live game nor the HUD is queried.
struct HandsetArt {
    HandsetArt(){
        Gdiplus::GdiplusStartupInput init;
        init.SuppressExternalCodecs=TRUE;
        if(Gdiplus::GdiplusStartup(&token,&init,nullptr)!=Gdiplus::Ok)token=0;
    }
    ~HandsetArt(){if(token)Gdiplus::GdiplusShutdown(token);}
    HandsetArt(const HandsetArt&)=delete;
    HandsetArt& operator=(const HandsetArt&)=delete;
    bool raster(const View& v,std::vector<uint8_t>& rgba) noexcept {
        using namespace handset_detail;
        try{
            if(v.homeStrip)return token && strip(v,rgba);
            if(!token || (!v.menu && !cover(v.cover)))return false;
            rgba.resize(size_t(width)*height*4);
            {
                gp::Bitmap bmp(width,height,width*4,PixelFormat32bppPARGB,rgba.data());
                if(bmp.GetLastStatus()!=gp::Ok)return false;
                Page page(bmp,v.sunset?afterDark:daylight);
                if(v.sunset && v.menu){
                    gp::LinearGradientBrush base(gp::Rect(-2,-2,width+4,height+4),rgb(0x113749),rgb(0x0e1027),gp::LinearGradientModeForwardDiagonal);
                    page.check(page.g.FillRectangle(&base,-1,-1,width+2,height+2));
                    page.record(67,53);
                }else if(v.sunset)page.backdrop();
                else page.check(page.g.Clear(rgb(daylight.paper)));
                page.display(v);
                if(!page.valid)return false;
            }
            if(!v.menu && !v.library)for(int y=0;y<side;++y)
                std::memcpy(rgba.data()+((y+artY)*width+artX)*4,sleeve.data()+y*side*4,side*4);
            return true;
        }catch(...){return false;}
    }
private:
    // The same painter and lazy worker as the full app. The home row uses
    // one 820 x 76 texture fitted into the phone's 744 x 69 logical cell.
    // The shared decoder limits the long edge to 192 px. Work on a
    // bounded copy here on the existing painter thread. Keep RGBA byte
    // order end to end. A bad or delayed thumbnail never hides the title.
    static bool thumbnail(handset_detail::Page& p,const fm::CoverImage& art){
        using namespace handset_detail;
        const auto w=art.w,h=art.h;
        if(w<1 || h<1 || w>192 || h>192 || art.rgba.size()!=size_t(w)*h*4)return false;
        auto bytes=art.rgba;
        gp::Bitmap bmp(w,h,w*4,PixelFormat32bppARGB,bytes.data());
        if(bmp.GetLastStatus()!=gp::Ok)return false;
        const float side=float(std::min(w,h));
        gp::GraphicsPath frame;
        if(frame.AddArc(10,8,20,20,180,90)!=gp::Ok ||
           frame.AddArc(50,8,20,20,270,90)!=gp::Ok ||
           frame.AddArc(50,48,20,20,0,90)!=gp::Ok ||
           frame.AddArc(10,48,20,20,90,90)!=gp::Ok || frame.CloseFigure()!=gp::Ok)return false;
        gp::ImageAttributes edges;
        if(edges.SetWrapMode(gp::WrapModeTileFlipXY)!=gp::Ok)return false;
        const auto state=p.g.Save();
        const bool ok=p.g.SetClip(&frame)==gp::Ok &&
            p.g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic)==gp::Ok &&
            p.g.SetPixelOffsetMode(gp::PixelOffsetModeHalf)==gp::Ok &&
            p.g.DrawImage(&bmp,gp::RectF(10.f,8.f,60.f,60.f),(w-side)*.5f,(h-side)*.5f,
                          side,side,gp::UnitPixel,&edges)==gp::Ok;
        p.check(p.g.Restore(state));
        if(ok){
            gp::Pen line(rgb(p.colors.ink,53),1.f);
            p.check(p.g.DrawPath(&line,&frame));
        }
        return ok;
    }
    static bool strip(const View& v,std::vector<uint8_t>& rgba){
        using namespace handset_detail;
        if(v.title.empty() || !v.playing)return false;
        rgba.assign(size_t(stripWidth)*stripHeight*4,0);
        gp::Bitmap image(stripWidth,stripHeight,stripWidth*4,PixelFormat32bppARGB,rgba.data());
        if(image.GetLastStatus()!=gp::Ok)return false;
        const auto& ink=v.sunset ? afterDark : daylight;
        Page p(image,ink);
        gp::GraphicsPath path;
        constexpr int d=42;
        p.check(path.AddArc(1,1,d,d,180,90));
        p.check(path.AddArc(stripWidth-d-1,1,d,d,270,90));
        p.check(path.AddArc(stripWidth-d-1,stripHeight-d-1,d,d,0,90));
        p.check(path.AddArc(1,stripHeight-d-1,d,d,90,90));
        p.check(path.CloseFigure());
        gp::SolidBrush bg(rgb(ink.paper,245));
        gp::Pen edge(rgb(ink.muted,125),2.f);
        p.check(p.g.FillPath(&bg,&path));
        p.check(p.g.DrawPath(&edge,&path));
        // All three targets are the same size. The row starts at x=480
        // in the 744-unit layout. Icons match the native focus centres.
        // A combined symbol stays accurate across a cached play/pause toggle.
        const bool dock=v.note=="buttons" || v.note=="idle";
        const bool idle=v.note=="idle";
        const auto glyph=idle?ink.muted:ink.accent;
        auto skip=[&](float x,int dir){
            p.triangle(x-dir*4,38,16,dir,glyph);
            p.line(x+dir*14,24,x+dir*14,52,5,glyph);
        };
        auto toggle=[&](float x){
            p.triangle(x-10,38,15,1,glyph);
            p.line(x+8,26,x+8,50,5,glyph);p.line(x+18,26,x+18,50,5,glyph);
        };
        if(idle || !v.cover || !thumbnail(p,*v.cover))p.record(40,38);
        if(dock){
            constexpr auto x=[](float u){return u*float(stripWidth)/744.f;};
            p.text(82,36,433,37,idle?ink.muted:ink.ink,v.title,true,gp::StringAlignmentNear,
                   v.title.find(' ')<12?gp::StringTrimmingEllipsisWord:gp::StringTrimmingEllipsisCharacter);
            p.line(x(480),15,x(480),61,2,ink.rule);
            skip(x(522),-1);
            toggle(x(612));
            skip(x(702),1);
        }else{
            p.text(83,36,438,36,ink.ink,v.title,true,gp::StringAlignmentNear,
                   v.title.find(' ')<12?gp::StringTrimmingEllipsisWord:gp::StringTrimmingEllipsisCharacter);
            const bool key=v.note=="K",ps=v.note=="R3";
            auto legend=[&](float x,std::string_view keyName,int dir){
                if(dir)skip(x-24,dir);else toggle(x-25);
                p.text(x-2,37,46,25,ink.ink,keyName,true);
                p.line(x-51,16,x-51,60,2,ink.rule);
            };
            legend(572,key?"J":ps?"L1":"LB",-1);legend(673,v.note,0);legend(775,key?"L":ps?"R1":"RB",1);
        }
        p.g.Flush(gp::FlushIntentionSync);
        return p.valid;
    }
    ULONG_PTR token=0;
    std::vector<uint8_t> sleeve;
    std::weak_ptr<const fm::CoverImage> last;
    bool cached=false,blank=false;
    bool cover(const std::shared_ptr<const fm::CoverImage>& src){
        using namespace handset_detail;
        const bool valid=src && src->w>0 && src->h>0 && src->w<=4096 && src->h<=4096 &&
            src->rgba.size()==size_t(src->w)*src->h*4;
        if(cached && (valid?(!blank && last.lock()==src):blank))return true;
        cached=false;
        sleeve.resize(side*side*4);
        gp::Bitmap bmp(side,side,side*4,PixelFormat32bppPARGB,sleeve.data());
        if(bmp.GetLastStatus()!=gp::Ok)return false;
        Page page(bmp);
        page.check(page.g.Clear(rgb(daylight.ink)));
        if(valid){
            // Decode once per change into a bounded, aspect-fitted square.
            auto bytes=src->rgba;
            gp::Bitmap image(src->w,src->h,src->w*4,PixelFormat32bppARGB,bytes.data());
            if(image.GetLastStatus()!=gp::Ok)return false;
            const float scale=float(side)/std::max(src->w,src->h);
            const float w=src->w*scale,h=src->h*scale;
            gp::ImageAttributes borders;
            borders.SetWrapMode(gp::WrapModeTileFlipXY);
            page.check(page.g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic));
            page.check(page.g.SetPixelOffsetMode(gp::PixelOffsetModeHalf));
            page.check(page.g.DrawImage(&image,gp::RectF((side-w)/2,(side-h)/2,w,h),
                             0.f,0.f,float(src->w),float(src->h),gp::UnitPixel,&borders));
            page.g.Flush(gp::FlushIntentionSync);
        }else page.sunset();
        last=src;blank=!valid;
        return cached=page.valid;
    }
};
} // namespace vicephone
