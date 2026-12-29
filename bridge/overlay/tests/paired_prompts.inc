// Exercise the same bindings, names and layout as the live wheel. No device I/O.
static int check_paired_prompts(const fs::path& root){
    fs::create_directories(root);
    const std::string ini="controls_preset=auto\nbutton_names=auto\nshow_controls=1\n"
        "pause_hold_seconds=2\nsource_hold_seconds=4\nwheel_volume=1\nspotify_auto_car=1\n";
    g_cfg=parse_config(ini);
    REQUIRE(g_cfg.show_controls && g_cfg.spotify_auto_car && g_cfg.controls_device==3);
    g_pad_prompts={};
    REQUIRE(xbox_names());
    for(bool xbox:{false,true}){
        if(xbox) g_pad_prompts.update(0,parse_pad("X"),false,true);
        else g_pad_prompts.update(parse_pad("SQUARE"),0,true,false);
        REQUIRE(xbox_names()==xbox);
        for(bool kb:{true,false}){
            g_last_input.keyboard=kb;
            fm::OverlayState o;
            o.xbox_names=xbox_names();
            o.controls_title="CUSTOM RADIO CONTROLS";
            o.controls=controls_list(true,false,2);
            const auto& r=o.controls;
            REQUIRE(r.size()==10 && controls_list(false,true,1).size()==8);
            const char* keys[]={"P","=","-","O","U","0","9",".",",","["};
            const char* xb[]={"RS","X","X","RT","LT","Y","B","Menu","View",""};
            const char* ps[]={"R3","Square","Square","R2","L2","Triangle","Circle","Options","Create",""};
            const char* notes[]={"HOLD 2S","TAP","HOLD 0.8S","","","","","HOLD 4S","HOLD 4S",""};
            for(size_t i=0;i<r.size();++i){
                REQUIRE(r[i].paired && r[i].keyboard==keys[i] && r[i].buttons==(xbox?xb[i]:ps[i]));
                REQUIRE(r[i].pad_note==notes[i]);
            }
            o.np_title="A track title";o.np_artist="An artist";
            for(auto [w,h]:{std::pair{1280.f,720.f},{1920.f,1080.f},{2560.f,1440.f},
                           {3840.f,2160.f},{3440.f,1440.f},{1280.f,960.f}}){
                auto measure=[h](fm::hud::Face f,const std::string& t){
                    const float em=h*(f==fm::hud::button?.02f:f==fm::hud::body?.023f:.027f);
                    return fm::hud::Size{em*.56f*float(t.size()),em};
                };
                const auto cards=fm::hud::layout(o,w,h,true,true,measure);
                const auto& c=cards.controls;
                REQUIRE(c.glyphs.size()==19 && c.labels.size()==16);
                REQUIRE(c.x>=0 && c.y>=0 && c.x+c.w<=w*.44f && c.y+c.h<=h);
                REQUIRE(cards.track.y+cards.track.h<=c.y || cards.track.x>=c.x+c.w);
                const auto& gs=c.glyphs;
                for(size_t j=0;j<gs.size();++j){
                    const auto& p=gs[j];
                    REQUIRE(p.x>=0 && p.x+p.w<=c.w+.01f && p.y>=0 && p.y+p.h<=c.h);
                    REQUIRE(p.keyboard==!(j%2));
                    const auto& base=gs[j%2];
                    REQUIRE(std::abs((p.x+p.w/2)-(base.x+base.w/2))<.5f);
                    if(j%2){
                        REQUIRE(gs[j-1].x+gs[j-1].w<p.x);
                        if(p.image)REQUIRE(std::string(p.image).starts_with(xbox?"xbox-":"ps-"));
                    }
                    for(const auto& t:c.labels){
                        REQUIRE(t.x>=0 && t.x+t.width<=c.w+.01f && t.y>=0 && t.y+t.height<=c.h);
                        if(t.y+t.height<=p.y || t.y>=p.y+p.h)continue;
                        REQUIRE(t.x+t.width<=p.x || t.x>=p.x+p.w);
                    }
                }
                REQUIRE(gs[3].image && std::string(gs[3].image)==(xbox?"xbox-x":"ps-x"));
                if(w==1920 && kb){
                    std::ofstream out(root/(xbox?"xbox.tsv":"ps.tsv"));
                    out<<"panel\t"<<c.w<<"\t"<<c.h<<"\n";
                    for(const auto& box:c.boxes)
                        out<<"box\t"<<box.x<<'\t'<<box.y<<'\t'<<box.w<<'\t'<<box.h<<'\t'<<box.r<<'\t'<<box.g<<'\t'<<box.b<<'\t'<<box.a<<'\n';
                    for(const auto& t:c.labels)
                        out<<"text\t"<<t.x<<'\t'<<t.y<<'\t'<<t.width<<'\t'<<t.height<<'\t'<<t.text<<'\t'<<t.shade<<'\n';
                    for(const auto& g:c.glyphs)
                        out<<"icon\t"<<g.x<<'\t'<<g.y<<'\t'<<g.w<<'\t'<<g.h<<'\t'<<g.key<<'\t'<<(g.image?g.image:"")<<'\t'<<int(g.keyboard)<<'\n';
                    REQUIRE(out.good());
                }
            }
        }
    }
    g_cfg=parse_config(ini+"pause_hold_seconds=1.5\nwheel_volume=0\n");
    auto map=controls_list(true,false,2);
    REQUIRE(map[0].pad_note=="HOLD 1.5S" && map[5].buttons.empty() && map[5].keyboard=="0");
    g_cfg=parse_config(ini+"controls_preset=keyboard\n");
    for(const auto& hint:controls_list(true,false,2))REQUIRE(hint.buttons.empty());
    g_cfg=parse_config(ini+"controls_preset=dualsense\n");
    for(const auto& hint:controls_list(true,false,2))REQUIRE(hint.keyboard.empty());
    g_cfg=parse_config(ini+"button_names=playstation\n");
    REQUIRE(g_cfg.button_names==1);
    REQUIRE(controls_list(true,false,1)[1].buttons=="Square");
    g_cfg=parse_config(ini+"button_names=xbox\n");
    REQUIRE(controls_list(true,false,1)[1].buttons=="X");
    std::puts("PASS live wheel bindings, Xbox / PS glyphs beside keys, 6 display sizes, keyboard, remap and controller overrides");
    return 0;
}
