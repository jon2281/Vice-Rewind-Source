#pragma once
#include <cstdint>
#include <string>
namespace vicebubble {
inline bool fresh(uint64_t now,uint64_t then){return then && now>=then && now-then<250;}
enum class Command {none,play,next,previous};
enum Input : unsigned {back=1,toggle=2,forward=4,stick=8,blocked=16};
// Shoulder buttons also form Vice Rewind's chord. Send a single skip only
// on a clean tap's release, after checking the entire gesture for overlap.
struct Shoulders {
    bool armed=false;
    unsigned pressed=0;
    uint64_t down=0;
    unsigned sample(unsigned leftRight,unsigned other,uint64_t now){
        if((other && (leftRight || pressed)) || (leftRight && leftRight!=back && leftRight!=forward) ||
           (pressed && leftRight && pressed!=leftRight)){
            armed=false;pressed=0;return blocked;
        }
        if(!leftRight){
            const auto tap=pressed && now>=down && now-down<=700 ? pressed : 0u;
            pressed=0;armed=!other;return tap;
        }
        if(armed){pressed=leftRight;down=now;armed=false;}
        return pressed?0u:blocked;
    }
};
struct Keys {
    bool armed=false,holding=false;
    uint64_t down=0,after=0;
    Command poll(bool live,unsigned bits,uint64_t now){
        if(!live || (bits&blocked) || (bits&(bits-1))){
            holding=armed=false;return Command::none;
        }
        if(holding){
            if(bits!=stick && bits!=0){holding=false;return Command::none;}
            const bool skip=now>=down && now-down>=550;
            if(bits && !skip)return Command::none;
            holding=false;after=now+260;
            return skip?Command::next:Command::play;
        }
        if(!bits){armed=now>=after;return Command::none;}
        if(!armed)return Command::none;
        armed=false;
        if(bits==stick){holding=true;down=now;return Command::none;}
        after=now+260;
        return bits==back?Command::previous:bits==forward?Command::next:Command::play;
    }
};
} // namespace vicebubble
