// Offline public API contract. No game, renderer, INI or live plugin required.
#include "../src/menu_vise_pause.hpp"
#include <array>
#include <cstdio>
#include <string_view>

using namespace fm::pause_row::api15;
namespace {
std::array<Entry,3> rows{};
uint32_t count{}, opens{}, selected{}, restored{}, removed{};
bool veto{};
vise_status_t VISE_CALL capability(void*,vise_str_view_t key,int32_t* out){
    *out=std::string_view(key.data,key.len)=="pause_menu";
    return VISE_OK;
}
vise_status_t VISE_CALL add(void*,const Entry* e,vise_handle_t* h){
    if(veto || count==rows.size())return VISE_ERR_UNAVAILABLE;
    rows[count++]=*e;
    *h={count,9};
    return VISE_OK;
}
vise_status_t VISE_CALL remove(void*,vise_handle_t){++removed;return VISE_OK;}
vise_status_t VISE_CALL active(void*,vise_handle_t h,int32_t enabled){
    selected=enabled?h.id:0;
    return VISE_OK;
}
vise_status_t VISE_CALL restore(void*,vise_handle_t h){
    restored=h.id;
    selected=0;
    return VISE_OK;
}
void radio(){opens=1;}
void rewind_settings(){opens=2;}
bool route(void* p){return p==&opens;}
std::string_view label(const Entry& e){return {e.label.data,e.label.len};}
}
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"failed %d: %s\n",__LINE__,#x);return 1;}}while(false)
int main(){
    struct Stub {vise_host_api_v1 host{};Operations extension{};} fake{};
    auto& host=fake.host;
    host.abi_major=1;host.abi_minor=10;host.size=sizeof(fake);
    host.query_capability=capability;
    Operations operations{add,remove,active,restore};
    std::memcpy(reinterpret_cast<unsigned char*>(&fake)+offset,&operations,sizeof(operations));
    PausePage first,second;
    using Result=PausePage::Result;
    CHECK(first.supported(&host)&&second.supported(&host));
    CHECK(first.defer(radio,route,true)&&second.defer(rewind_settings,route,true));
    CHECK(!count);
    CHECK(first.register_on_tick()==Result::added);
    CHECK(second.register_on_tick(false,true)==Result::added);
    CHECK(second.register_on_tick(false,true)==Result::idle&&count==2);
    CHECK(label(rows[0])=="Custom Radio Settings"&&label(rows[1])=="Rewind Settings");
    CHECK(rows[0].flags==1&&rows[1].flags==1);
    Entry quit{};quit.label={"Quit Game",9};vise_handle_t q{};
    CHECK(add(nullptr,&quit,&q)==VISE_OK&&q.id==3&&label(rows[2])=="Quit Game");
    auto& page=rows[1];
    CHECK(!page.on_select(page.user,{2,8})&&!opens);
    CHECK(!page.on_select(page.user,{2,9})&&opens==2);
    Command c{};c.size=sizeof(c);c.event=&opens;
    CHECK(!page.on_command(page.user,{2,9},&c));
    CHECK(second.activate()&&selected==2);
    CHECK(page.on_command(page.user,{2,9},&c));
    c.event=&count;
    CHECK(!page.on_command(page.user,{2,9},&c)); // native Back
    CHECK(second.finish()&&restored==2&&!selected);
    CHECK(!rows[0].on_select(rows[0].user,{1,9})&&opens==1);
    CHECK(first.activate()&&selected==1&&first.finish()&&restored==1);
    second.stop();
    veto=true;
    CHECK(second.supported(&host)&&second.defer(rewind_settings,route,true));
    CHECK(second.register_on_tick(false,true)==Result::failed);
    CHECK(second.register_on_tick(false,true)==Result::idle);
    CHECK(first.activate()&&first.finish()&&restored==1);
    second.stop();first.stop();
    CHECK(removed==2);
    std::puts("PASS public registration, row order, independent commands, focus, fallback and teardown");
}
