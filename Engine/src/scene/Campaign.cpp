#include <atlas/scene/Campaign.hpp>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace atlas {
namespace {
void checkId(const std::string& key) {
    if(key.empty() || key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")!=std::string::npos)
        throw std::invalid_argument("Invalid story identifier");
}
void validate(const Story& story) {
    checkId(story.version);
    std::set<std::string> visiting,visited;
    auto visit=[&](auto& self,const std::string& key)->void {
        checkId(key);
        if(visited.contains(key)) return;
        if(!visiting.insert(key).second) throw std::invalid_argument("Repeated mission in story graph");
        auto node=story.missions.find(key);
        if(node==story.missions.end() || node->second.empty()) throw std::invalid_argument("Missing mission or outcomes");
        for(auto& [name,outcome]:node->second) {
            checkId(name);
            if(outcome.routes.empty() || !outcome.routes.back().required.empty())
                throw std::invalid_argument("Each outcome needs a fallback route");
            for(auto& route:outcome.routes) {
                if(route.required.empty() && &route!=&outcome.routes.back())
                    throw std::invalid_argument("Fallback must come last");
                if(!route.destination.empty()) self(self,route.destination);
            }
        }
        visiting.erase(key);
        visited.insert(key);
    };
    visit(visit,story.start);
    if(visited.size()!=story.missions.size()) throw std::invalid_argument("Unreachable mission");
}
std::string readSlot(const std::filesystem::path& slot) {
    std::ifstream input(slot,std::ios::binary);
    input.exceptions(std::ios::badbit);
    if(!input) throw std::runtime_error("Cannot open campaign");
    return {std::istreambuf_iterator<char>(input),{}};
}
}
Campaign::Campaign(Story graph,std::filesystem::path file)
    :story(std::move(graph)),slot(std::move(file)) {
    validate(story);
    state.mission=story.start;
    state.journal="ATLAS1 "+story.version+"\n";
    if(!std::filesystem::exists(slot)) return;
    auto bytes=readSlot(slot);
    if(!bytes.starts_with(state.journal)) throw std::runtime_error("Incompatible story version");
    std::istringstream records(bytes.substr(state.journal.size()));
    std::string key,result;
    while(records>>key>>result) apply(state,key,result);
    if(state.journal!=bytes || state.outcomes.empty()) throw std::runtime_error("Invalid campaign journal");
}
void Campaign::apply(State& next,const std::string& key,const std::string& result) const {
    if(key.empty() || key!=next.mission) throw std::logic_error("Mission is not current");
    const auto& outcome=story.missions.at(key).at(result);
    next.facts.insert(outcome.facts.begin(),outcome.facts.end());
    next.outcomes.emplace(key,result);
    next.journal+=key+" "+result+"\n";
    for(auto& route:outcome.routes) {
        bool eligible=true;
        for(auto& fact:route.required) if(!next.facts.contains(fact)) eligible=false;
        if(eligible) { next.mission=route.destination; return; }
    }
    throw std::logic_error("Missing continuation");
}
void Campaign::resolve(const std::string& mission,const std::string& result) {
    State next=state;
    apply(next,mission,result);
    if(std::filesystem::exists(slot)) {
        if(readSlot(slot)!=state.journal) throw std::runtime_error("Save slot changed");
    } else if(!state.outcomes.empty()) throw std::runtime_error("Save slot disappeared");
    auto temp=slot;
    temp+=".pending";
    std::ofstream out;
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out.open(temp,std::ios::binary|std::ios::trunc);
    out<<next.journal;
    out.close();
    std::filesystem::rename(temp,slot);
    state=std::move(next);
}
}
