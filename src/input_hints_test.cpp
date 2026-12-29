#include "input_hints.h"
#include <cassert>
#include <initializer_list>
#include <cstring>
int main(){
    using namespace vice_input;
    Press p;
    for(unsigned k:{0x22u,0x11u,0x12u,0x52u,0x91u}){
        assert(!p.update(k,0,false,false,false,false));
        assert(!p.update(k,0,false,false,false,true));
    }
    assert(p.update(Backtick,0,false,false,false,false));
    assert(p.update(Backtick,0,false,false,true,false));
    assert(p.update(0x22,0,false,false,false,true));
    p.block();
    assert(!p.update(Backtick,0,false,false,true,false));
    assert(!p.update(Backtick,0,false,false,false,false));
    assert(!p.update(Backtick,0,false,false,false,true));
    assert(!p.update(Backtick,41,false,true,false,false));
    assert(!p.update(Backtick,41,false,false,true,false));
    assert(!p.update(Backtick,0,false,false,false,true));
    assert(p.update(0xdf,0x29,false,false,false,false));
    assert(!p.update(0xdf,0,false,false,false,true));
    LastDevice hints;
    hints.sample(1000,100,0,false);hints.sample(1300,100,16,false);
    assert(!hints.keyboard);
    hints.sample(1400,110,32,false);assert(hints.keyboard);
    hints.sample(1600,110,32,true);assert(hints.keyboard);
    hints.sample(1700,110,0,false);hints.sample(1800,110,0,true);assert(!hints.keyboard);
    assert(strstr(injury(true),"Backtick") && strstr(boundary(false),"LB + RB"));
}
