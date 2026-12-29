#pragma once
// Native phone layout only. The existing script indexes the first children
// by number, so append ONE element last. The selectable variant needs spatial
// navigation between rows. Neither variant moves or resizes the original rows.
// See NOTES-533.md for the source of the RBF0 format and row landmarks.
#include "../third_party/vicehook-ui/rbf.hpp"
#include "vice_home_buttons.hpp"
#include <algorithm>
#include <array>
#include <string_view>
#include <span>
#include <limits>

namespace vicehome {
inline constexpr char artName[]="vice_air_now_playing_533";
inline constexpr char rowName[]="IMG_ViceAirNowPlaying";
using Bytes=std::vector<uint8_t>;
enum class Layout { other, installed, conflict, format, mismatch, occupied, unsafe, memory, pending, unsupported, disabled };
inline const char* reason(Layout s){
    switch(s){
    case Layout::installed:return "stock gap ready";
    case Layout::conflict:return "another home widget already owns this space";
    case Layout::format:return "unexpected phone resource format";
    case Layout::mismatch:return "unrecognized phone layout";
    case Layout::occupied:return "native gap too small or occupied";
    case Layout::unsafe:return "layout round trip differed";
    case Layout::memory:return "layout preparation failed";
    case Layout::pending:return "waiting for the original phone layout";
    case Layout::unsupported:return "unrecognized UI reader or another owner";
    case Layout::disabled:return "disabled";
    default:return "not a phone layout";
    }
}
namespace detail {
using namespace va_rbf;
inline bool candidate(std::span<const uint8_t> in){
    if(in.size()<4096 || in.size()>512*1024 || std::memcmp(in.data(),"RBF0",4)!=0)return false;
    const std::string_view data((const char*)in.data(),in.size());
    return data.find("WPAN_AppList")!=data.npos && data.find("GRD_HomeScreenContent")!=data.npos;
}
inline bool value(const Tokens& v,size_t i,std::string_view wanted){
    if(!i || i+2>=v.size() || v[i].type!=kStruct || v[i+1].type!=kData || v[i+2].type!=kClose)return false;
    auto s=std::string_view(v[i+1].value);
    if(!s.empty() && s.back()==0)s.remove_suffix(1);
    return s==wanted;
}
inline size_t named(const Tokens& v,std::string_view s){
    size_t node=0;
    for(size_t i=0;i<v.size();++i){
        if(v[i].type!=kStruct || v[i].name!="Item")continue;
        if(value(v,child(v,i,"Name"),s)){
            if(node)return 0;
            node=i;
        }
    }
    return node;
}
inline size_t attribute(const Tokens& v,size_t n,uint8_t kind,const char* key){
    if(!n || n>=v.size())return 0;
    const size_t end=past(v,n)-1;
    for(size_t i=n+1;i<end;i=past(v,i)){
        if(v[i].type==kind && v[i].name==key && v[i].value.size()==8)return i;
    }
    return 0;
}
inline int64_t rowOf(const Tokens& v,size_t item){
    const size_t x=attribute(v,child(v,item,"DependencyLayoutParams"),kInt,"row");
    int64_t r=-1;
    if(x)std::memcpy(&r,v[x].value.data(),sizeof r);
    return r;
}
inline bool childOf(const Tokens& v,size_t section,size_t node){
    if(!section || !node)return false;
    const size_t end=past(v,section)-1;
    for(size_t i=section+1;i<end;i=past(v,i))if(i==node)return true;
    return false;
}
inline bool stockGap(const Tokens& v,size_t table){
    size_t n=0;
    const auto end=past(v,table)-1;
    for(size_t i=table+1;i<end;i=past(v,i)){
        if(v[i].type!=kStruct || v[i].name!="Item" || n++!=3)continue;
        if(!value(v,child(v,i,"type"),"SIZING_TYPE_PIXEL"))return false;
        const auto x=attribute(v,i,kFloat,"size");
        if(!x)return false;
        double d=0; std::memcpy(&d,v[x].value.data(),sizeof d);
        return d>=78.0 && d<=92.0;
    }
    return false;
}
inline size_t navFlags(const Tokens& v,size_t grid){
    const auto set=child(v,grid,"BehaviorSet");
    if(!set)return 0;
    auto list=child(v,set,"Behaviors");
    if(!list)return 0;
    size_t flags=0;
    for(size_t i=list+1,end=past(v,list)-1;i<end;i=past(v,i)){
        if(v[i].type!=kStruct || v[i].name!="Item" || i+1>=v.size() ||
           v[i+1].type!=kString || v[i+1].value!="uiScreenNavigationBehavior" ||
           !value(v,child(v,i,"Name"),"navigable"))continue;
        const auto nav=child(v,i,"NavData");
        if(!nav || flags)return 0;
        flags=child(v,nav,"Flags");
        if(!flags)return 0;
    }
    return flags;
}
// Use the app list's grid placement type without copying its behavior.
inline Tokens makeRow(const Tokens& base,size_t apps,bool controls=false){
    const auto place=child(base,apps,"DependencyLayoutParams");
    const auto row=attribute(base,place,kInt,"row");
    if(!place || !row)return {};
    Tokens out;
    put(out,{open("Item",1),type(controls?"rage__fwuiPanel":"UIImage")});
    buttons::box(out,744,69,"HALIGN_CENTER");
    if(controls)buttons::nav(out,buttons::baseNav);
    else{
        put(out,{open("SpecializedLayoutParams",1),type("rage__fwuiStretchParams")});
        word(out,"Stretch","FILL");out.push_back(close());
    }
    const auto offset=out.size();
    out.insert(out.end(),base.begin()+place,base.begin()+past(base,place));
    out[offset+row-place]=number(kInt,"row",3);
    word(out,"Name",rowName);
    if(controls)buttons::contents(out,artName);
    else word(out,"TiledTextureId",artName);
    out.push_back(close());
    return out;
}
inline Layout edit(std::span<const uint8_t> in,Bytes& out,bool request,bool* active){
    Tokens v;
    if(!read(in.data(),in.size(),v) || v.size()<4)return Layout::format;
    const size_t grid=named(v,"GRD_HomeScreenContent");
    const size_t apps=named(v,"WPAN_AppList");
    const size_t widget=named(v,"PAN_Widget_Container");
    if(!grid || !apps || !widget || apps+1>=v.size())return Layout::mismatch;
    const auto kids=child(v,grid,"Children"), sizing=child(v,grid,"SpecializedLayoutParams");
    if(!kids || !sizing || !childOf(v,kids,widget) || !childOf(v,kids,apps) ||
       v[apps+1].type!=kString || v[apps+1].value!="rage__fwuiWrapPanel" ||
       rowOf(v,widget)!=2 || rowOf(v,apps)!=4)return Layout::mismatch;
    const auto rows=child(v,sizing,"rows");
    if(!rows || !stockGap(v,rows))return Layout::occupied;
    const auto where=past(v,kids)-1;
    if(where>=v.size() || v[where].type!=kClose)return Layout::format;
    for(size_t i=kids+1;i<where;i=past(v,i))
        if(v[i].type==kStruct && v[i].name=="Item" && rowOf(v,i)==3)return Layout::occupied;
    const auto old=write(v);
    if(old.size()!=in.size() || std::memcmp(in.data(),old.data(),in.size()))return Layout::unsafe;
    const auto flags=request?navFlags(v,grid):0;
    const bool controls=flags && flags<where && (value(v,flags,buttons::baseNav) || value(v,flags,buttons::gridNav));
    auto row=makeRow(v,apps,controls);
    if(row.empty())return Layout::mismatch;
    auto updated=v;
    if(controls)updated[flags+1].value.assign(buttons::gridNav,sizeof buttons::gridNav);
    updated.insert(updated.begin()+where,row.begin(),row.end());
    auto data=write(updated);
    if(data.size()<=in.size() || data.size()>in.size()+(controls?12288:2048))return Layout::unsafe;
    // Removing the single node and reverting the one nav flag must give the
    // exact stock bytes, including the wallpaper binding and script data.
    Tokens check;
    if(!read(data.data(),data.size(),check) || check!=updated ||
       named(check,rowName)!=where || rowOf(check,where)!=3 ||
       past(check,where)!=where+row.size())return Layout::unsafe;
    const auto image=controls?named(check,buttons::imageName):where;
    if(!image || !value(check,child(check,image,"TiledTextureId"),artName))return Layout::unsafe;
    if(controls){
        if(!value(check,flags,buttons::gridNav) ||
           !value(check,navFlags(check,where),buttons::baseNav))return Layout::unsafe;
        const auto stack=named(check,buttons::stackName);
        if(!stack || !childOf(check,child(check,where,"Children"),stack) ||
           !value(check,navFlags(check,stack),buttons::ownNav))return Layout::unsafe;
        check[flags+1]=v[flags+1];
    }
    check.erase(check.begin()+where,check.begin()+where+row.size());
    if(check!=v || write(check)!=old)return Layout::unsafe;
    if(active)*active=controls;
    out.swap(data);
    return Layout::installed;
}
} // detail
inline Layout prepare(std::span<const uint8_t> in,Bytes& out,bool request=false,bool* active=nullptr) noexcept {
    out.clear();
    if(active)*active=false;
    if(!detail::candidate(in))return Layout::other;
    const std::string_view raw((const char*)in.data(),in.size());
    if(raw.find(rowName)!=raw.npos || raw.find(artName)!=raw.npos || raw.find(buttons::imageName)!=raw.npos ||
       raw.find("VICE_AIR_HOME_")!=raw.npos || raw.find(buttons::stackName)!=raw.npos ||
       raw.find("PRE_Custom_Card")!=raw.npos || raw.find("PAN_Custom_Card")!=raw.npos)
        return Layout::conflict;
    try{return detail::edit(in,out,request,active);}
    catch(...){out.clear();return Layout::memory;}
}
} // namespace vicehome
