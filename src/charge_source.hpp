#pragma once
#include <cstdint>

// The CW2217 uses positive microamps into H1. Both controller flags can
// stay asserted throughout an unplug. An active A7 board draws considerably
// more than 20 mA on battery, including during display-off idle.
struct ChargeSource {
    int stable=-1, candidate=-1;
    int64_t since=0;
    static int classify(int ua, bool wire, bool configured){
        if(ua<=-5000000 || ua>=5000000)return -1;
        if(ua<=-20000)return 0;
        if(ua>=20000)return 1;
        if(ua>=-10000 && (wire||configured))return 1;
        return -1;
    }
    // Return a confirmed edge only. Startup and invalid samples never
    // synthesize one. A dead band keeps small changes from toggling state.
    int update(int64_t now,int level){
        if(level<0){candidate=stable;since=now;return -1;}
        if(stable<0){stable=candidate=level;since=now;return -1;}
        if(level!=candidate){candidate=level;since=now;}
        if(level==stable || now-since<(level?250:620))return -1;
        return stable=level;
    }
};
