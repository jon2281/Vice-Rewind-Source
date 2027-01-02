// The effect's settings file: what a player writes in it, and what is wrong in it.
#include "main.h"

#include "effect.h"

#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    using effect::Kind;
    effect::Settings s = effect::parse("");
    CHECK(s.kind == Kind::Sandevistan && s.copies == 8 && s.world == 0x00FF60);
    s = effect::parse("effet = aucun # rien\r\nnombre_copies=12\nforce_fond = 40\nfond = FF00AA\n");
    CHECK(s.kind == Kind::None && s.copies == 12 && s.world == 0xFF00AA && s.worldStrength > 0.39f && s.worldStrength < 0.41f);
    s = effect::parse("nombre_copies = 900\nfond = vert\n#copie_fin = 000000\nduree = x\necart = nan\n");
    CHECK(s.copies == effect::kMostCopies && s.world == 0x00FF60 && s.to == 0x40FF80 && s.life > 1.5f && s.spacing > 0.4f);
    CHECK(effect::parse("effet = basique").kind == Kind::Basic && effect::parse("style = rgb").rainbow);
    s = effect::parse("style = rouge\ncopie_fin = 0000FF");
    CHECK(s.world == 0xFF2020 && s.to == 0x0000FF);
    s = effect::parse("effect = basic\nstyle = red\nbackground_strength = 50\ncopies = 4\nspacing = 0.8\nduration = 2.5\ncopy_start = 112233\ncopy_middle = 445566\ncopy_end = 778899\n");
    CHECK(s.kind == Kind::Basic && s.world == 0xFF2020 && s.worldStrength > 0.49f && s.worldStrength < 0.51f && s.copies == 4 && s.spacing > 0.79f && s.life > 2.49f && s.from == 0x112233 && s.middle == 0x445566 && s.to == 0x778899);
    CHECK(effect::parse("effect = none").kind == Kind::None);
    int cases=0;
    for (int h : {-1,0,1,71}) for (Kind k : {Kind::None,Kind::Basic,Kind::Sandevistan}) {
        Kind drawn=effect::effectiveKind(k,h);
        if(k!=Kind::Sandevistan)CHECK(drawn==k);
        else if(h<=0)CHECK(drawn==Kind::Basic);
        else CHECK(drawn==k);
        for(int n : {0,1,6,16}) {
            CHECK(effect::allowPool(k,h,n)==(h>0 && k==Kind::Sandevistan && n>0));
            ++cases;
        }
    }
    CHECK(effect::kind()==Kind::Basic); // default settings, absent hook
    // An unsupported host must return before even asking for game natives.
    effect::frame(Ped{}, nullptr, nullptr, .016);
    printf("effect: %d settings checks, no-render overlay and no world calls passed\n", cases);
    return 0;
}
