#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <future>
#include <map>
#include <optional>
#include <stdexcept>
#include <vector>

namespace atlas {
struct Cell {
    int x,z;
    auto operator<=>(const Cell&) const = default;
};

// Build CPU data off-thread. Only the calling thread creates/destroys GPU resources.
// Cell (0,0) begins at the origin, including its lower bounds.
template<class Data,class Resident> class WorldStream {
    float span;
    int radius;
    std::function<Data(Cell)> build;
    std::function<Resident(Cell,Data&&)> upload;
    std::map<Cell,Resident> loaded;
    Cell pending{};
    // Only valid after a complete scan with no outstanding builds.
    // Neighbour priority may change inside a tile while the grid is filling.
    std::optional<Cell> settled;
    std::future<Data> job;
public:
    WorldStream(float size,int range,decltype(build) loader,decltype(upload) commit)
        :span(size),radius(range),build(std::move(loader)),upload(std::move(commit)) {
        if(!(size>0) || range<0) throw std::invalid_argument("Invalid streaming grid");
    }
    const auto& cells() const { return loaded; }
    size_t arrivals=0,evictions=0;
    void update(float x,float z,bool warm=false) {
        Cell center{int(std::floor(x/span)),int(std::floor(z/span))};
        if(settled==center) return;
        // Invalidate before any eviction or callback, including throwing ones.
        settled.reset();
        auto distance=[&](Cell c){return std::max(std::abs(c.x-center.x),std::abs(c.z-center.z));};
        evictions+=std::erase_if(loaded,[&](auto& entry){return distance(entry.first)>radius+1;});
        auto commit=[&](Cell c,Data data) {
            loaded.emplace(c,upload(c,std::move(data)));
            ++arrivals;
        };
        if(job.valid() && (warm || job.wait_for(std::chrono::seconds(0))==std::future_status::ready)) {
            auto data=job.get();
            if(distance(pending)<=radius && !loaded.contains(pending)) commit(pending,std::move(data));
        }
        // Never allow a teleport to land in an absent cell.
        if(!loaded.contains(center)) commit(center,build(center));
        if(job.valid()) return;
        // Distance to the footprint, so a nearby seam takes priority over
        // a diagonal cell on the opposite side of the player.
        double best=-1;
        for(int i=-radius;i<=radius;i++) for(int j=-radius;j<=radius;j++) {
            Cell c{center.x+i,center.z+j};
            if(loaded.contains(c)) continue;
            if(warm) { commit(c,build(c)); continue; }
            auto gap=[&](double pos,int index) {
                return std::max(0.,std::abs(pos-(index+.5)*span)-.5*span);
            };
            double dx=gap(x,c.x),dz=gap(z,c.z),d=dx*dx+dz*dz;
            if(best<0 || d<best) { best=d; pending=c; }
        }
        if(best>=0) job=std::async(std::launch::async,build,pending);
        else settled=center;
    }
};
}
