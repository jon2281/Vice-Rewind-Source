// Keep a bounded pool for road vehicles only. An unsupported vehicle still
// rewinds on its real track. It never needs a decorative physical duplicate.
vice_trail::Visit g_visit{};
void keepCars(Ped me, double t) {
    static Entity in{};
    static double since=0;
    const Entity current = PED::IS_PED_IN_ANY_VEHICLE(me,FALSE,FALSE,FALSE)
        ? PED::GET_VEHICLE_PED_IS_USING(me,FALSE) : Entity{};
    const Entity car = current.valid() && ENTITY::DOES_ENTITY_EXIST(current) &&
        ENTITY::IS_ENTITY_A_VEHICLE(current) ? current : Entity{};
    if(car!=in){in=car; since=t;}
    if(t-since<2.0)return;
    const auto model = car.valid()?vice_trail::model(car):0;
    if(car!=g_carOf || model!=g_visit.model){
        for(const auto& c:g_cars)if(c.age>=0)return;
        for(auto& c:g_cars)removeCopy(c);
        g_carOf=car;
        g_carSize={};
        g_carPlaced=false;
        g_visit={model,vice_trail::vehicleType(model)};
#ifndef VICE_TRAIL_TEST
        if(car.valid())va_support::note(va_support::Event::vehicle,static_cast<unsigned>(g_visit.type));
#endif
        if(!vice_trail::road(g_visit.type)){
            if(car.valid()){
                logLine("Rewind: visual trail skipped for non-road or unclassified vehicle");
#ifndef VICE_TRAIL_TEST
                va_support::note(va_support::Event::unsupported);
#endif
            }
            return;
        }
        g_carSize=sizeOf(car);
    }
    if(!car.valid() || !g_carSize.ok || g_visit.interrupted ||
       !vice_trail::road(g_visit.type) || world::railSpeed(car))return;
    const int count=std::min(g_set.copies,kMostCars);
    for(int i=0;i<count;++i){
        Copy& c=g_cars[i];
        if(c.ped.valid()){
            if(ENTITY::DOES_ENTITY_EXIST(c.ped))continue;
            // The engine discarded a hidden entity. Do not keep replacing it.
            c={};g_visit.stop();
            logLine("Rewind: trail pool stopped after losing a copy");
#ifndef VICE_TRAIL_TEST
            va_support::note(va_support::Event::poolStopped);
#endif
            return;
        }
        if(!g_visit.claim(static_cast<unsigned>(i),static_cast<unsigned>(count)))continue;
#ifndef VICE_TRAIL_TEST
        va_support::note(va_support::Event::attempt,static_cast<unsigned>(g_visit.type));
#endif
        const auto at=ENTITY::GET_ENTITY_COORDS(car,TRUE);
        if(!std::isfinite(at.x)||!std::isfinite(at.y)||!std::isfinite(at.z)){g_visit.stop();return;}
        Vehicle made{};
        // spawnVehicle yields. Validate the result AND the source on return
        // before changing collision, appearance or position on any entity.
        const bool madeOk=spawnVehicle(model,Vector3{at.x,at.y,at.z-40},0,&made)!=FALSE;
        if(!madeOk || !made.valid() || made==car || made==me || !ENTITY::DOES_ENTITY_EXIST(made) ||
           !ENTITY::IS_ENTITY_A_VEHICLE(made) || vice_trail::model(made)!=model ||
           VEHICLE::GET_PED_IN_VEHICLE_SEAT(made,-1).valid() || VEHICLE::GET_VEHICLE_NUMBER_OF_PASSENGERS(made)!=0){
            g_visit.stop();
            logLine("Rewind: unsafe trail result, stopped for this vehicle");
#ifndef VICE_TRAIL_TEST
            va_support::note(va_support::Event::poolStopped);
#endif
            return;
        }
        for(const Copy& old:g_cars)if(old.ped==made){g_visit.stop();return;}
        const Ped after=PLAYER::PLAYER_PED_ID();
        const bool same=after.valid() && after==me && ENTITY::DOES_ENTITY_EXIST(after) &&
           PED::IS_PED_IN_ANY_VEHICLE(after,FALSE,FALSE,FALSE) &&
           PED::GET_VEHICLE_PED_IS_USING(after,FALSE)==car && ENTITY::DOES_ENTITY_EXIST(car) &&
           vice_trail::model(car)==model && g_set.kind==Kind::Sandevistan && i<g_set.copies;
        if(!g_visit.valid(same,g_running,vice_scene::blocked())){
            // Only discard the fresh, verified, empty copy. Never sweep the world.
            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&made));
            g_visit.stop();
            return;
        }
        c={}; c.ped=made;
        ENTITY::SET_ENTITY_COLLISION(made,FALSE,FALSE,FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(made,TRUE);
        ENTITY::SET_ENTITY_INVINCIBLE(made,TRUE);
        world::dress(made,world::partsOf(car));
        return;
    }
}
