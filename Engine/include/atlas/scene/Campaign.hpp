#pragma once
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace atlas {
// Routes are evaluated in declaration order after applying the outcome.
// An empty destination explicitly ends the story.
struct StoryRoute {
    std::set<std::string> required;
    std::string destination;
};
struct StoryOutcome {
    std::set<std::string> facts;
    std::vector<StoryRoute> routes;
};
using Mission = std::map<std::string,StoryOutcome>;
struct Story {
    std::string version, start;
    std::map<std::string,Mission> missions;
};

// Use one writer per save slot. Facts are permanent within a run.
class Campaign {
    Story story;
    std::filesystem::path slot;
    struct State {
        std::string mission;
        std::set<std::string> facts;
        std::map<std::string,std::string> outcomes;
        std::string journal;
    } state;
    void apply(State&,const std::string&,const std::string&) const;
public:
    Campaign(Story,std::filesystem::path);
    Campaign(const Campaign&)=delete;
    Campaign& operator=(const Campaign&)=delete;
    std::string current() const { return state.mission; }
    bool finished() const { return state.mission.empty(); }
    bool has(const std::string& fact) const { return state.facts.contains(fact); }
    const auto& outcomes() const { return state.outcomes; }
    void resolve(const std::string& mission,const std::string& outcome);
};
}
