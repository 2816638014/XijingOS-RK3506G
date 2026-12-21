// Synthetic charging sequence, no board logs required.
#include "../src/charge_source.hpp"
#include <cassert>
#include <climits>
#include <iostream>
#include <string>
#include <vector>
struct Sample {int64_t t;int ua;bool wire,configured;};
int main(){
    std::vector<Sample> data;
    // Keep the USB state deliberately stale during battery operation.
    for(int t=0;t<=60000;t+=50)
        data.push_back({t,t<15000?120000:t<27000?-210000:-3500,true,true});
    for(int interval:{350,500,1000}){
        int cases=0;
        for(int phase=0;phase<interval;phase+=10){
            ChargeSource src;
            size_t j=0;std::vector<int> events;
            for(auto at=data.front().t+phase;at<=data.back().t;at+=interval){
                while(j+1<data.size()&&data[j+1].t<=at)++j;
                auto s=data[j];assert(s.wire&&s.configured);
                int e=src.update(at,src.classify(s.ua,s.wire,s.configured));
                if(e!=-1)events.push_back(e);
            }
            assert((events==std::vector<int>{0,1}));++cases;
        }
        std::cout<<"interval="<<interval<<" ms phases="<<cases<<" exactly one unplug and one replug PASS\n";
    }
    ChargeSource detector;
    auto check=[&](int t,int current,int expect=-1){
        assert(detector.update(t,detector.classify(current,true,true))==expect);
    };
    check(0,130000);check(350,-3200);check(700,-241000);check(1050,-230000);
    check(1400,0);check(1750,-239000);check(2100,INT_MIN);check(2450,-251000);
    check(2800,-247000);check(3150,-249000,0);check(3500,-15000);
    check(3850,-3840);check(4200,-3680,1);check(4550,135000);check(4900,-2700);
    assert(detector.classify(32000,false,false)==1);
    assert(detector.classify(INT_MIN,true,true)==-1);
    std::cout<<"startup, brief dips, missing sample, trickle and DCP PASS\n";
}
