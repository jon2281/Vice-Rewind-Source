// Construct small synthetic documents in the game's layout format, never
// export game data. The same parser is compiled into the private plug-in.
#include "vice_home_layout.hpp"
#include <cassert>
#include <iostream>
#include <random>
#include <chrono>

using namespace vicehome;
using namespace va_rbf;
namespace {
void panel(Tokens& v,const char* name,int row,const char* kind="rage__fwuiPanel"){
    put(v,{open("Item",1),type(kind),open("DependencyLayoutParams",1),
           type("rage__GridParams"),number(kInt,"row",row),close()});
    word(v,"Name",name);
    v.push_back(close());
}
Bytes home(int height=84,bool occupied=false,int reminder=2,int apps=4,
           bool other=false,bool secondAppList=false,bool version=true,const char* nav=nullptr){
    Tokens v;
    if(version)v.push_back({kVersion,{},std::string("\x02\x00",2)});
    put(v,{open("Layout"),open("UIScreen"),open("Children"),open("Item",1),type("rage__fwuiGrid"),
        open("SpecializedLayoutParams",1),type("rage__GridParams"),open("rows")});
    for(int i=0;i<10;i++){
        put(v,{open("Item"),number(kFloat,"size",i==3?height:56)});
        word(v,"type",i==3 && other?"SIZING_TYPE_AUTO":"SIZING_TYPE_PIXEL");
        v.push_back(close());
    }
    put(v,{close(),close()});
    if(nav)buttons::nav(v,nav);
    word(v,"Name","GRD_HomeScreenContent");
    v.push_back(open("Children"));
    panel(v,"RECT_HomeScreenBG",0);
    panel(v,"IMG_Wallpaper",0,"UIImage");
    panel(v,"Status",0);
    panel(v,"PAN_Widget_Container",reminder);
    panel(v,"WPAN_AppList",apps,"rage__fwuiWrapPanel");
    panel(v,"GRD_AppName",6);
    panel(v,"other",7);
    if(occupied)panel(v,"AnotherMod",3);
    if(secondAppList)panel(v,"WPAN_AppList",4);
    put(v,{close(),close(),close()});
    // Unknown fields outside the grid must survive the edit byte for byte.
    word(v,"UnrelatedScreen",std::string(3500,'z').c_str());
    put(v,{close(),close()});
    return write(v);
}
void expectSafe(const Bytes& raw,bool ask=false){
    auto before=raw;
    Bytes out{7};
    bool buttonsReady=true;
    auto r=prepare(raw,out,ask,&buttonsReady);
    if(r==Layout::installed){
        assert(out.size()>raw.size() && out.size()<=raw.size()+(buttonsReady?12288:2048));
        Tokens doc;
        assert(read(out.data(),out.size(),doc));
        size_t n=detail::named(doc,rowName);
        assert(n && detail::rowOf(doc,n)==3);
        if(buttonsReady){
            assert(ask && doc[n+1].value=="rage__fwuiPanel");
            Tokens original;assert(read(raw.data(),raw.size(),original));
            auto flags=detail::navFlags(doc,detail::named(doc,"GRD_HomeScreenContent"));
            assert(flags && detail::value(doc,flags,buttons::gridNav));
            doc[flags+1]=original[flags+1];
            assert(detail::value(doc,detail::navFlags(doc,n),buttons::baseNav));
            auto children=child(doc,n,"Children");
            const auto im=detail::named(doc,buttons::imageName);
            assert(detail::childOf(doc,children,im) && detail::value(doc,child(doc,im,"TiledTextureId"),artName));
            // The old generic panel passed selection simulations but only
            // Previous could be reached on the device. Verify the layout too.
            const auto stack=detail::named(doc,buttons::stackName);
            assert(stack && detail::childOf(doc,children,stack));
            assert(past(doc,im)==stack && past(doc,stack)==past(doc,children)-1);
            assert(doc[stack+1].value=="rage__fwuiStackPanel");
            assert(detail::value(doc,detail::navFlags(doc,stack),
                "NAV_FLAGS_WRAPPING_X NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV"));
            const auto sp=child(doc,stack,"SpecializedLayoutParams");
            assert(doc[sp+1].value=="rage__StackPanelParams");
            assert(detail::value(doc,child(doc,sp,"orientation"),"PANEL_ORIENT_HORIZONTAL"));
            const auto dim=[&](size_t f,const char* key){
                const auto index=detail::attribute(doc,f,kFloat,key);assert(index);
                double value{};std::memcpy(&value,doc[index].value.data(),sizeof value);
                return value;
            };
            auto rowLP=child(doc,stack,"LayoutParams");
            assert(detail::value(doc,child(doc,rowLP,"horizontalAlignment"),"HALIGN_RIGHT"));
            const auto width=dim(rowLP,"width"),padding=dim(sp,"padding");
            assert(width==264 && padding==6);
            children=child(doc,stack,"Children");assert(children);
            int controls=0;
            double x=744-width;
            for(auto i=children+1;i<past(doc,children)-1;i=past(doc,i)){
                const auto lp=child(doc,i,"LayoutParams");
                const auto size=dim(lp,"width");
                assert(size==84 && dim(lp,"height")==63);
                assert(x+size/2==522+90*controls);
                x+=size+padding;
                assert(doc[i+1].value=="rage__fwuiPanel");
                auto set=child(doc,i,"BehaviorSet");assert(set);
                auto list=child(doc,set,"Behaviors");assert(list);
                const auto focus=list+1,select=past(doc,focus);
                assert(doc[focus+1].value=="uiScreenFocusableBehavior");
                assert(doc[select+1].value=="uiScreenSelectableBehavior");
                assert(detail::value(doc,child(doc,select,"Message"),"rage__fwuiInputMessageAccept"));
                auto op=child(doc,select,"ScriptEventOp");
                assert(op && detail::value(doc,child(doc,op,"EventChannel"),"CELLPHONE"));
                const char* names[]={buttons::prev,buttons::toggle,buttons::next};
                assert(controls<3 && detail::value(doc,child(doc,op,"HashParameter"),names[controls]));
                ++controls;
            }
            assert(controls==3 && x-padding==744);
        }else{
            assert(doc[n+1].value=="UIImage" && !child(doc,n,"Children"));
            assert(!child(doc,n,"BehaviorSet") && !child(doc,n,"BindingSet"));
            assert(detail::value(doc,child(doc,n,"TiledTextureId"),artName));
        }
        assert(n>detail::named(doc,"WPAN_AppList") && n>detail::named(doc,"GRD_AppName"));
        doc.erase(doc.begin()+n,doc.begin()+past(doc,n));assert(write(doc)==raw);
        Bytes second;assert(prepare(out,second)==Layout::conflict && second.empty());
    }else assert(!buttonsReady && out.empty());
    assert(before==raw);
}
}
int main(){
    Bytes out,raw=home();
    bool active=false;
    auto rich=home(84,false,2,4,false,false,true,buttons::baseNav);
    assert(prepare(rich,out,true,&active)==Layout::installed && active);
    expectSafe(rich,true);expectSafe(rich,false);
    auto other=home(84,false,2,4,false,false,true,"OTHER_NAV");
    assert(prepare(other,out,true,&active)==Layout::installed && !active);expectSafe(other,true);
    auto spatial=home(84,false,2,4,false,false,true,buttons::gridNav);
    assert(prepare(spatial,out,true,&active)==Layout::installed && active);expectSafe(spatial,true);
    assert(prepare(raw,out,true,&active)==Layout::installed && !active);
    std::mt19937 test(535);
    for(size_t j=0;j<650;++j){
        auto damaged=rich;
        for(unsigned i=0;i<1+j%4;++i)damaged[test()%damaged.size()]^=uint8_t(1u<<(test()%8));
        expectSafe(damaged,true);
    }
    assert(prepare(raw,out)==Layout::installed);
    expectSafe(raw);
    auto compact=home(84,false,2,4,false,false,false);
    assert(prepare(compact,out)==Layout::installed);expectSafe(compact);
    assert(prepare(home(48),out)==Layout::occupied && out.empty());
    assert(prepare(home(84,true),out)==Layout::occupied && out.empty());
    assert(prepare(home(84,false,2,4,true),out)==Layout::occupied);
    assert(prepare(home(84,false,1),out)==Layout::mismatch);
    assert(prepare(home(84,false,2,5),out)==Layout::mismatch);
    assert(prepare(home(84,false,2,4,false,true),out)==Layout::mismatch);
    Bytes huge(512*1024+1,65);assert(prepare(huge,out)==Layout::other);
    auto duplicate=raw;
    duplicate.insert(duplicate.end(),raw.begin()+4,raw.end());
    assert(prepare(duplicate,out)==Layout::format && out.empty());
    Bytes alien=raw;alien[0]='T';assert(prepare(alien,out)==Layout::other);
    for(size_t n=0;n<raw.size();++n){
        auto r=prepare({raw.data(),n},out);
        assert(r!=Layout::installed && out.empty());
    }
    // Local, repeatable malformed, foreign and truncated regression inputs.
    std::mt19937 rng(533);
    for(size_t j=0;j<2500;++j){
        auto s=raw;
        for(size_t i=0;i<1+j%7;++i)s[rng()%s.size()]^=uint8_t(1u<<(rng()%8));
        expectSafe(s);
    }
    auto start=std::chrono::steady_clock::now();
    for(unsigned i=0;i<128;++i)assert(prepare(raw,out)==Layout::installed);
    std::cout<<"PASS native Home row, complete preservation of existing elements, "
              <<raw.size()<<" truncations + 2500 mutations, synthetic layout avg "
              <<std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/128
              <<" us, once per home load.\n";
    return 0;
}
