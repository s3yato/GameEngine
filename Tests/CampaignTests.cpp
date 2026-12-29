#include <atlas/scene/Campaign.hpp>
#include <chrono>
#include <fstream>
#include <stdexcept>
using namespace atlas;
namespace fs=std::filesystem;
static void check(bool ok) {
    if(!ok) throw std::runtime_error("Campaign check failed");
}
static void rejects(auto action) {
    try { action(); } catch(const std::exception&) { return; }
    throw std::runtime_error("Invalid campaign transition accepted");
}
int main() {
    auto root=fs::temp_directory_path()/("AtlasCampaign-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directory(root));
    auto slot=root/"student.save";
    Story story{"student.v1","delivery",{}};
    auto& m=story.missions;
    m["delivery"]["partner_lost"]={{"dead.max"},{{{},"rent"}}};
    m["delivery"]["paid"]={{"paid.delivery"},{{{},"rent"}}};
    m["rent"]["due"]={{},{{{"dead.max"},"night_shift"},{{},"garage_with_max"}}};
    m["night_shift"]["paid"]={{"paid.shift"},{{{},""}}};
    m["garage_with_max"]["paid"]={{"paid.garage"},{{{},""}}};
    {
        Campaign game(story,slot),stale(story,slot);
        rejects([&]{ game.resolve("delivery","unknown"); });
        check(!fs::exists(slot));
        game.resolve("delivery","partner_lost");
        rejects([&]{ game.resolve("delivery","paid"); });
        rejects([&]{ stale.resolve("delivery","paid"); });
    }
    {
        Campaign game(story,slot);
        check(game.has("dead.max") && game.current()=="rent");
        game.resolve("rent","due");
        check(game.current()=="night_shift");
        game.resolve("night_shift","paid");
    }
    Campaign end(story,slot);
    check(end.finished() && end.has("dead.max") && end.has("paid.shift"));
    rejects([&]{ end.resolve("night_shift","paid"); });
    Campaign other(story,root/"other.save");
    other.resolve("delivery","paid");
    other.resolve("rent","due");
    check(other.current()=="garage_with_max" && !other.has("dead.max"));
    Campaign broken(story,root/"missing"/"save");
    rejects([&]{ broken.resolve("delivery","paid"); });
    check(broken.current()=="delivery" && broken.outcomes().empty());
    std::ofstream(slot,std::ios::app)<<"partial";
    rejects([&]{ Campaign invalid(story,slot); });
    m["night_shift"]["paid"].routes.back().destination="delivery";
    rejects([&]{ Campaign cycle(story,root/"cycle"); });
    m["night_shift"]["paid"].routes.clear();
    rejects([&]{ Campaign stuck(story,root/"stuck"); });
    fs::remove_all(root);
}
