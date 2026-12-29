#include <atlas/scene/WorldStream.hpp>
#include <thread>
#include <iostream>
using namespace atlas;
int main() {
    std::vector<Cell> order;
    WorldStream<Cell,Cell> priority(48,2,[](Cell c){return c;},
        [&](Cell c,Cell){ order.push_back(c); return c; });
    priority.update(-.1f,23);
    priority.update(-.1f,23,true);
    if(order.size()!=25 || order[0]!=Cell{-1,0} || order[1]!=Cell{0,0}) return 5;
    // A settled shortcut must not hide a missing neighbour, a negative
    // boundary crossing, or a failed build during a teleport.
    bool fail=false;
    WorldStream<Cell,Cell> stable(48,1,[&](Cell c){
        if(fail) throw std::runtime_error("Tile unavailable");
        return c;
    },[](Cell c,Cell){return c;});
    stable.update(0,0,true);
    for(int i=0;i<50;++i) stable.update(i*.9f,i*.8f,i%2==0);
    if(stable.arrivals!=9 || stable.evictions!=0) return 6;
    stable.update(-.001f,0,true);
    if(!stable.cells().contains({-2,0}) || stable.arrivals!=12) return 7;
    fail=true;
    try { stable.update(480,480,true); return 8; }
    catch(const std::runtime_error&) { fail=false; }
    stable.update(-.001f,0,true);
    if(stable.cells().size()!=9 || !stable.cells().contains({-1,0})) return 9;
    auto owner=std::this_thread::get_id();
    bool worker=false;
    WorldStream<std::thread::id,Cell> stream(48,2,[](Cell){return std::this_thread::get_id();},
        [&](Cell c,std::thread::id source){
            if(owner!=std::this_thread::get_id()) throw std::runtime_error("Off-thread upload");
            worker|=source!=owner;
            return c;
        });
    stream.update(-.1f,0,true);
    if(!stream.cells().contains({-3,0}) || stream.cells().size()!=25) return 1;
    stream.update(1,0);
    stream.update(1,0,true);
    if(!worker || !stream.cells().contains({2,0})) return 2;
    stream.update(1000,1000);
    stream.update(-2000,-2000,true);
    if(stream.cells().size()!=25 || !stream.cells().contains({-42,-42})) return 3;
    for(int i=0;i<200;++i) {
        stream.update(i*48,0,true);
        if(stream.cells().size()>49 || !stream.cells().contains({i,0})) return 4;
    }
    std::cout<<stream.arrivals<<" in, "<<stream.evictions<<" out\n";
}
