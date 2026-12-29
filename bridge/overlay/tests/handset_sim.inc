// No invoker, screen, HUD or wallpaper API supplied for this fixture.
struct FakeWorker {
    bool queued=false,wait=false,wrongSize=false;
    vicephone::View page;
    int requests=0;
    void send(const vicephone::View& v){
        assert(v.homeStrip && v.playing && !v.title.empty());
        page=v;queued=true;++requests;
    }
    void discard(){queued=false;}
    bool take(std::vector<uint8_t>& out){
        assert(queued);if(wait)return true;
        queued=false;
        out.assign(wrongSize?690*1206*4:vicephone::stripWidth*vicephone::stripHeight*4,0x61);
        return true;
    }
};
struct Glass {
    struct {int id=0;bool attached=false,closing=false;} surface;
    FakeWorker worker;
    bool session=false;
    uint64_t back_until=0;
} phone_glass;
