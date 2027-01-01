#pragma once
// Only the keyboard callback can start a backtick press. A shortcut held
// across an input owner change must be released before it can start again.
namespace vice_input {
constexpr unsigned Backtick=0xc0; // VK_OEM_3 on the US layout
inline bool matches(unsigned vk,unsigned scan,bool extended) {
    return !extended && (vk==Backtick || (scan==0x29 && vk>=0xba && vk<=0xe2));
}
struct Press {
    bool down=false;
    unsigned active=0;
    bool update(unsigned vk,unsigned scan,bool extended,bool modified,bool repeat,bool up) {
        if(up && vk==active){active=0;down=false;}
        if(!up && !active && !repeat && matches(vk,scan,extended)){
            active=vk;
            down=!modified;
        }
        return down;
    }
    void block(){down=false;}
};
struct LastDevice {
    bool keyboard=true,analog=false;
    unsigned keys=0,buttons=0;
    unsigned long long lastKb=0;
    void sample(unsigned long long now,unsigned lastInput,unsigned pad,bool movement){
        if(lastInput && lastInput!=keys){
            if(keys){keyboard=true;lastKb=now;}
            keys=lastInput;
        }
        // Keyboard-to-controller mapping creates a synthetic pad input on
        // the same tick. A real button or stick edge can take over later.
        if(((pad&~buttons) || (movement&&!analog)) && now>lastKb+250)keyboard=false;
        buttons=pad;analog=movement;
    }
};
inline const char* injury(bool keyboard,bool playStation=false){
    if (playStation && !keyboard) return "Low health  -  Hold L1 + R1 to rewind";
    return keyboard?"Low health  -  Hold Backtick to rewind":"Low health  -  Hold LB + RB to rewind";
}
inline const char* boundary(bool keyboard,bool playStation=false){
    if (playStation && !keyboard) return "Start of rewind  -  Release L1 + R1";
    return keyboard?"Start of rewind  -  Release Backtick":"Start of rewind  -  Release LB + RB";
}
} // namespace vice_input
