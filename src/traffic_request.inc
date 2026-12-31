// Exact public VISE 1.2.1 tracked-vehicle calls. Uses only ViceHook's SDK
// dispatcher and the four existing script fibers. No process-wide polling.
traffic_request::Models g_carModels;
traffic_request::Counts g_carCounts;
std::array<uint32_t,4> g_carRequests{};
struct CarRequest {
    uint64_t key;
    Vector3 at;
    float radians;
    unsigned round;
    double from;
    Vehicle made{};
    // VISE builtins (vise_builtins.hpp) and STREAMING (ViceHook natives.h).
    // The entity and model are 128 and 64 bits respectively. The old 32-bit
    // Hash typedef would discard the high half of a model key.
    static constexpr uint64_t createId=0x5649534554525631ull, resultId=0x5649534554525231ull, releaseId=0x5649534554525831ull;
    static constexpr uint64_t loadedId=0x622A2E49ED7C4747ull, requestId=0x9DB903CF05D701C5ull, dropId=0xD742B065B5269106ull;
    static bool available() {
        static const bool present=nativeExists(createId) && nativeExists(resultId) && nativeExists(releaseId)
            && nativeExists(loadedId) && nativeExists(requestId) && nativeExists(dropId);
        return present;
    }
    bool current() const {return g_rewinding && round==g_ghostRound && g_cursor>=from;}
    bool loaded() const {return vh::invoke<BOOL>(loadedId,key)!=FALSE;}
    void request() const {vh::invoke<void>(requestId,key);}
    void drop() const {vh::invoke<void>(dropId,key);}
    void yieldFrame(bool slow) const {WAIT(slow?100:0);}
    void legacy() {
        if (!spawnVehicle(key,at,radians*57.29578f,&made)) made={};
    }
    uint32_t create() const {
        auto freeId=std::find(g_carRequests.begin(),g_carRequests.end(),0u);
        if(freeId==g_carRequests.end())return 0;
        *freeId=vh::invoke<uint32_t>(createId,key,at,radians);
        return *freeId;
    }
    int result(uint32_t id) {
        nativeInit(resultId);
        nativePush64(id);
        const uint64_t* ret=nativeCall();
        if (!ret) return 0;
        const int state=static_cast<int>(ret[0]);
        if (state==2) made=Vehicle{ret[1],ret[2]};
        return state;
    }
    void release(uint32_t id) const {
        auto it=std::find(g_carRequests.begin(),g_carRequests.end(),id);
        if(!id || it==g_carRequests.end())return;
        vh::invoke<void>(releaseId,id);
        *it=0;
    }
    static void shutdown(){
        // A plugin unload can stop the script fibers before stack unwinding.
        for(auto& id:g_carRequests)if(id){
            vh::invoke<void>(releaseId,id);
            id=0;
        }
        for(auto& model:g_carModels.owners){
            if(model.users && model.requested)vh::invoke<void>(dropId,model.key);
            model={};
        }
    }
    bool vehicle() const {
        return made.valid() && ENTITY::DOES_ENTITY_EXIST(made) && ENTITY::IS_ENTITY_A_VEHICLE(made);
    }
    bool safeCar() const {
        return vehicle() && !g_timeline.last(made) && !VEHICLE::GET_PED_IN_VEHICLE_SEAT(made,-1).valid() &&
            (!g_player.valid() || !ENTITY::DOES_ENTITY_EXIST(g_player) || !seated(g_player,made));
    }
    bool match() const {return safeCar() && entityModelKey(made)==key;}
    void disown() {
        if (safeCar()) ENTITY::SET_VEHICLE_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&made));
        made={};
    }
    void discard() {
        if (match()) remove(made);
        else disown();
        made={};
    }
};
