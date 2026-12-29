#include <atlas/scene/WorldStream.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

int main() {
    using namespace atlas;
    using Clock=std::chrono::steady_clock;
    WorldStream<Cell,Cell> stream(48,3,[](Cell c){return c;},[](Cell c,Cell){return c;});
    stream.update(0,0,true);
    constexpr int frames=300000;
    std::array<double,7> samples{};
    for(auto& ns:samples) {
        auto start=Clock::now();
        for(int i=0;i<frames;++i) {
            // Moving within a single resident 48 m tile. No allocation,
            // cell generation, uploads or graphics commands in this interval.
            stream.update(float(i%47),float((i/47)%47));
        }
        ns=std::chrono::duration<double,std::nano>(Clock::now()-start).count()/frames;
        if(stream.arrivals!=49 || stream.evictions || stream.cells().size()!=49) return 1;
    }
    std::sort(samples.begin(),samples.end());
    std::cout<<"Warm 7x7 grid, 7 runs of "<<frames<<" updates, median "
             <<samples[3]<<" ns/update, range "<<samples.front()<<" to "<<samples.back()<<"\n";
}
