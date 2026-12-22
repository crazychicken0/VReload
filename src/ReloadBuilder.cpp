#include "ReloadBuilder.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <string_view>
#include <vector>

namespace
{
    using nlohmann::json;
    using Point = std::array<float, 3>;
    // translation, then the rotation's rows, in the weapon's space
    using Pose = std::array<float, 12>;

    // a part counts as moving when its grab point travels this far (units) or it turns this much (degrees)
    constexpr float MOVES = 1.5f;
    constexpr float TURNS = 10.0f;
    // between two frames, the least that is motion
    constexpr float FRAME_MOVES = 0.04f;
    constexpr float FRAME_TURNS = 1.0f;
    // boundaries closer than this (seconds) are one
    constexpr float MERGE = 0.08f;
    constexpr float SHORTEST = 0.05f;
    // moves that start together and share this much of the shorter one are one motion of the hand
    constexpr float TOGETHER = 0.6f;
    // so are one that goes on this much within another, and lasts this much of it at least
    constexpr float WITHIN = 0.9f;
    constexpr float WITHIN_LEAST = 0.5f;
    // an ammo part that goes this far from its seat is taken out; nearer, it is a breech that opens
    constexpr float LEAVES = 20.0f;
    // a magazine the game's sound says comes out leaves by less, in a small gun: this far, and past its own size this often
    constexpr float LEAVES_SMALL = 8.0f;
    constexpr float LEAVES_SIZE = 1.5f;
    // a jump this long in a frame isn't motion: the node is placed late, or by another mesh
    constexpr float JUMP = 25.0f;
    // a longer frame covers more
    constexpr float JUMP_FRAME = 1.0f / 30.0f;
    // a hinge turns at least this far
    constexpr float HINGE = 20.0f;
    // an ammo part this near its seat, as a share of the way it went, is in
    constexpr float SEATED = 0.04f;
    // a part with a smaller bound has no mesh on this gun: the animation moves an empty node
    constexpr float NO_MESH = 0.5f;
    // a part with a larger bound carries something far away from it (loose rounds, kept out of sight)
    constexpr float TOO_LARGE = 40.0f;
    // what a latch does at least: turn, or slide
    constexpr float LATCH_TURNS = 40.0f;
    constexpr float LATCH_SLIDES = 3.0f;
    // a latch closed by the hand closes this long after the ammo is in; sooner, the ammo's own seating closed it
    constexpr float LATCH_AFTER = 0.15f;
    // a bolt that turns less than this slides on a spring, which takes it home
    constexpr float BOLT_TURNS = 15.0f;
    // a bolt under another name slides this far at least, this much of it along the barrel
    constexpr float BOLT_SLIDES = 3.0f;
    constexpr float BOLT_STRAIGHT = 0.9f;
    // a bolt that goes back this long after the reload began is pulled by the hand; from its start, it was back, the gun empty
    constexpr float BOLT_BY_HAND = 0.12f;
    // the gap that loose rounds are loaded in is at least this long
    constexpr float LOAD_GAP = 0.3f;
    // a round the animation shows this often is loaded one at a time, the same one brought again and again
    constexpr std::size_t ROUNDS_SHOWN = 2;
    // rounds that are a part each: how far one is carried in sight, how near each other they go in, and how long apart
    constexpr float ROUND_CARRIED = 8.0f;
    constexpr float ROUND_NEAR = 6.0f;
    constexpr float ROUND_APART = 0.25f;
    // the loading port is at least this far from where the round ends up
    constexpr float PORT_FROM_SEAT = 2.0f;

    // the magazine's way in: over how far out from its seat it's measured, the shortest one, and how straight it must be
    constexpr float SLIDE_LENGTH = 12.0f;
    constexpr float SHORTEST_SLIDE = 2.0f;
    // seen over fewer frames, it was put there at once, by way of nowhere
    constexpr std::size_t SLIDE_FRAMES = 4;
    constexpr float SLIDE_OFF_LINE = 2.0f;
    constexpr float BEND_OFF_LINE = 1.0f; // of the last straight stretch of a way in that bends (a clip laid on top, then pushed down)

    constexpr std::string_view MAGAZINE = "WeaponMagazine";
    constexpr std::string_view BOLT = "WeaponBolt";

    struct State
    {
        Pose pose{};
        bool hidden = false;
    };

    struct Node
    {
        std::string parent;
        Point center{};
        float radius = 0.0f;
    };

    struct Recording
    {
        json header;
        std::map<std::string, Node> tree;
        std::vector<float> times;
        std::vector<int> ammo;
        std::vector<std::vector<std::string>> events;
        std::map<std::string, std::vector<std::optional<State>>> tracks;
        std::string end;
    };

    // frames [first, last] of the window in which a part moves without a rest
    struct Run
    {
        std::size_t first = 0;
        std::size_t last = 0;
    };

    struct Part
    {
        Point point{}; // where it's grabbed, in its own space
        std::vector<State> states; // over the window
        std::vector<Point> handles; // the grab point over the window, in the weapon's space
        std::vector<Run> runs;
        float reach = 0.0f;
        float turn = 0.0f;
        float radius = 0.0f;
        bool hides = false;
    };

    struct Step
    {
        std::string kind;
        std::string driver;
        float t0 = 0.0f;
        float t1 = 0.0f;
        std::vector<Point> path;
        json flags = json::object();

        [[nodiscard]] bool has(const char* flag) const
        {
            return flags.value(flag, false);
        }
    };

    Point sub(const Point& a, const Point& b)
    {
        return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
    }

    float dot(const Point& a, const Point& b)
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    Point cross(const Point& a, const Point& b)
    {
        return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    }

    float length(const Point& a)
    {
        return std::sqrt(dot(a, a));
    }

    float dist(const Point& a, const Point& b)
    {
        return length(sub(a, b));
    }

    float degrees(const float cosine)
    {
        return std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 180.0f / std::numbers::pi_v<float>;
    }

    Point origin(const Pose& pose)
    {
        return { pose[0], pose[1], pose[2] };
    }

    // a point of the part's to the weapon's space: the game's matrices are stored transposed (MatrixUtils)
    Point toWeapon(const Pose& m, const Point& p)
    {
        return { m[0] + m[3] * p[0] + m[6] * p[1] + m[9] * p[2], m[1] + m[4] * p[0] + m[7] * p[1] + m[10] * p[2], m[2] + m[5] * p[0] + m[8] * p[1] + m[11] * p[2] };
    }

    // and back: a point in the weapon's space to the part's
    Point fromWeapon(const Pose& m, const Point& p)
    {
        const Point d{ p[0] - m[0], p[1] - m[1], p[2] - m[2] };
        return { m[3] * d[0] + m[4] * d[1] + m[5] * d[2], m[6] * d[0] + m[7] * d[1] + m[8] * d[2], m[9] * d[0] + m[10] * d[1] + m[11] * d[2] };
    }

    // by the difference of the matrices, not the arc cosine of their trace: a recording has three decimals, which that
    // makes 2 degrees of noise
    float angleBetween(const Pose& a, const Pose& b)
    {
        float sum = 0.0f;
        for (std::size_t i = 3; i < 12; ++i) {
            sum += (a[i] - b[i]) * (a[i] - b[i]);
        }
        return 2.0f * std::asin((std::min)(1.0f, std::sqrt(sum / 8.0f))) * 180.0f / std::numbers::pi_v<float>;
    }

    double rounded(const float value, const double places)
    {
        return std::round(static_cast<double>(value) * places) / places;
    }

    json pointJson(const Point& p, const double places)
    {
        return { rounded(p[0], places), rounded(p[1], places), rounded(p[2], places) };
    }

    bool startsWith(const std::string_view text, const std::string_view start)
    {
        return text.substr(0, start.size()) == start;
    }

    // parts the hand never works: sights, the trigger, the physics bone, lights
    bool neverWorked(const std::string_view name)
    {
        return startsWith(name, "WeaponOptics") || startsWith(name, "WeaponTrigger") || startsWith(name, "LagBone") || startsWith(name, "PtLight");
    }

    bool isMagazineNode(const std::string_view name)
    {
        return startsWith(name, MAGAZINE);
    }

    Recording read(std::istream& in)
    {
        Recording rec;
        std::map<std::string, State> now;
        std::string line;
        float start = 0.0f;
        while (std::getline(in, line)) {
            const auto row = json::parse(line, nullptr, false);
            if (row.is_discarded() || !row.is_object()) {
                continue; // cut off by the game quitting as it was written
            }
            if (rec.header.is_null()) {
                if (!row.contains("gun")) {
                    return rec;
                }
                rec.header = row;
                for (const auto& e : row.value("tree", json::array())) {
                    Node node{ .parent = e.at(1).get<std::string>() };
                    if (e.size() >= 6) {
                        node.center = { e.at(2).get<float>(), e.at(3).get<float>(), e.at(4).get<float>() };
                        node.radius = e.at(5).get<float>();
                    }
                    rec.tree.emplace(e.at(0).get<std::string>(), node);
                }
                continue;
            }
            if (row.contains("end")) {
                rec.end = row.at("end").get<std::string>();
                continue;
            }
            const float ms = row.at("ms").get<float>();
            if (rec.times.empty()) {
                start = ms;
            }
            rec.times.push_back((ms - start) / 1000.0f);
            rec.ammo.push_back(row.value("ammo", -1));
            rec.events.push_back(row.value("ev", std::vector<std::string>{}));
            if (row.contains("n")) {
                for (const auto& [name, value] : row.at("n").items()) {
                    now[name] = { value.at("t").get<Pose>(), value.at("h").get<int>() != 0 };
                }
            }
            for (const auto& [name, state] : now) {
                auto& track = rec.tracks[name];
                track.resize(rec.times.size() - 1);
                track.emplace_back(state);
            }
        }
        for (auto& [name, track] : rec.tracks) {
            track.resize(rec.times.size());
        }
        return rec;
    }

    class Builder
    {
    public:
        explicit Builder(Recording recording)
            : _rec(std::move(recording))
        {}

        vreload::ReloadBuilder::Result build()
        {
            if (_rec.header.is_null() || _rec.times.size() < 10) {
                return { std::nullopt, "nothing was recorded" };
            }
            if (_rec.end != "refilled") {
                return { std::nullopt, "the reload didn't finish" };
            }
            findWindow();
            _magOut = hasMagazineOutSound();
            findParts();
            findMagIn();
            bool changesMagazine = false;
            if (const auto round = findRound(); !round.empty()) {
                stepsByRounds(round);
            } else if (const auto rounds = findRoundParts(); rounds.size() >= ROUNDS_SHOWN) {
                stepsByRoundParts(rounds);
            } else if (const auto ammo = findAmmo(); !ammo.empty()) {
                stepsByRole(ammo);
                changesMagazine = isMagazineNode(ammo) && !_steps.empty() && !_boltFirst;
                _ammo = ammo;
            } else {
                stepsByHinge();
            }
            const bool byRole = !_steps.empty();
            if (!byRole) {
                stepsByMotion();
                markClosing();
                addLoad();
                markSprings();
                markOpening();
                markCranks();
            }
            if (_steps.empty()) {
                return { std::nullopt, "no part of the gun moves in its reload" };
            }
            if (std::ranges::none_of(_steps,
                    [](const Step& s) {
                        return s.kind == "insert";
                    }) &&
                !_crank) {
                return { std::nullopt, "nothing goes into the gun in its reload" };
            }
            mergeTogether();
            // a cover over the ammo (a belt's) is opened before it comes out; what turns along with the bolt is its handle
            changesMagazine = changesMagazine && std::ranges::none_of(_steps, [&](const Step& s) {
                return s.kind == "move" && _covers.contains(s.driver);
            });
            addSounds();
            return { toJson(changesMagazine), {} };
        }

    private:
        [[nodiscard]] float at(const std::size_t frame) const
        {
            return _rec.times[_first + frame];
        }

        [[nodiscard]] std::optional<float> eventTime(const std::string_view name) const
        {
            for (std::size_t i = 0; i < _rec.events.size(); ++i) {
                for (const auto& e : _rec.events[i]) {
                    if (std::string_view(e).substr(0, e.find('|')) == name) {
                        return _rec.times[i];
                    }
                }
            }
            return std::nullopt;
        }

        // the reload's span: its state's in the animation graph, else the whole recording
        void findWindow()
        {
            _start = eventTime("reloadStateEnter").value_or(0.0f);
            _stop = eventTime("reloadStateExit").value_or(_rec.times.back());
            if (_stop <= _start) {
                _stop = _rec.times.back();
            }
            _first = 0;
            while (_first + 1 < _rec.times.size() && _rec.times[_first] < _start - 0.05f) {
                ++_first;
            }
            std::size_t last = _rec.times.size() - 1;
            while (last > _first + 1 && _rec.times[last] > _stop + 0.05f) {
                --last;
            }
            _count = last - _first + 1;
        }

        void findParts()
        {
            for (const auto& [name, track] : _rec.tracks) {
                if (neverWorked(name) || name.find('#') != std::string::npos) {
                    continue;
                }
                Part part;
                for (std::size_t i = 0; i < _count; ++i) {
                    if (const auto& state = track[_first + i]) {
                        // a part first written late stood there from the start
                        part.states.resize(part.states.empty() ? i : part.states.size(), *state);
                        part.states.push_back(*state);
                    }
                }
                if (part.states.size() != _count) {
                    continue;
                }
                if (const auto node = _rec.tree.find(name); node != _rec.tree.end()) {
                    part.radius = node->second.radius;
                    if (part.radius > NO_MESH) {
                        part.point = node->second.center;
                    }
                    if (part.radius > TOO_LARGE) {
                        if (const auto mesh = ownMesh(name); mesh != _rec.tree.end()) {
                            part.radius = mesh->second.radius;
                            part.point = fromWeapon(part.states.front().pose, toWeapon(_rec.tracks.at(mesh->first)[_first]->pose, mesh->second.center));
                        }
                    }
                }
                const bool magazine = isMagazineNode(name);
                if (part.radius <= NO_MESH && !magazine && name != BOLT) {
                    continue;
                }
                const auto& rest = part.states.front().pose;
                const auto isOrigin = [](const State& s) {
                    return std::abs(s.pose[0]) < 1e-4f && std::abs(s.pose[1]) < 1e-4f && std::abs(s.pose[2]) < 1e-4f;
                };
                // thrown to the weapon's origin: this mesh doesn't place it
                if (length(origin(rest)) > 150.0f || (!isOrigin(part.states.front()) && std::ranges::any_of(part.states, isOrigin))) {
                    continue;
                }
                bool jumps = false;
                for (std::size_t i = 0; i < _count; ++i) {
                    const auto& pose = part.states[i].pose;
                    part.handles.push_back(toWeapon(pose, part.point));
                    part.reach = (std::max)(part.reach, dist(part.handles[i], part.handles[0]));
                    part.turn = (std::max)(part.turn, angleBetween(pose, rest));
                    part.hides = part.hides || part.states[i].hidden != part.states[0].hidden;
                    // an ammo part already far away is swapped for the new one out of sight, or in a few frames by a fast hand
                    // and one out of sight can be put anywhere
                    const float slow = i > 0 ? std::clamp((at(i) - at(i - 1)) / JUMP_FRAME, 1.0f, 4.0f) : 1.0f;
                    jumps = jumps || (i > 0 && !part.states[i].hidden && !part.states[i - 1].hidden && dist(origin(pose), origin(part.states[i - 1].pose)) > JUMP * slow &&
                                         !(magazine && dist(origin(part.states[i - 1].pose), origin(rest)) > (_magOut ? 1.0f : 2.0f) * LEAVES));
                }
                if (part.reach < MOVES && part.turn < TURNS && !part.hides) {
                    continue;
                }
                if (jumps) {
                    if (magazine) {
                        _jumpers.emplace(name, std::move(part));
                    }
                    continue;
                }
                part.runs = runsOf(part);
                _parts.emplace(name, std::move(part));
            }
        }

        [[nodiscard]] static std::vector<Run> runsOf(const Part& part)
        {
            std::vector<Run> runs;
            for (std::size_t i = 1; i < part.states.size(); ++i) {
                if (dist(part.handles[i], part.handles[i - 1]) <= FRAME_MOVES && angleBetween(part.states[i].pose, part.states[i - 1].pose) <= FRAME_TURNS) {
                    continue;
                }
                if (!runs.empty() && i - runs.back().last <= 3) {
                    runs.back().last = i;
                } else {
                    runs.push_back({ i - 1, i });
                }
            }
            return runs;
        }

        // whether a part rides on another that moves
        [[nodiscard]] bool rides(const std::string& name) const
        {
            auto node = _rec.tree.find(name);
            while (node != _rec.tree.end() && !node->second.parent.empty()) {
                if (_parts.contains(node->second.parent)) {
                    return true;
                }
                node = _rec.tree.find(node->second.parent);
            }
            return false;
        }

        [[nodiscard]] bool isUnder(const std::string& name, const std::string_view ancestor) const
        {
            auto node = _rec.tree.find(name);
            while (node != _rec.tree.end() && !node->second.parent.empty()) {
                if (node->second.parent == ancestor) {
                    return true;
                }
                node = _rec.tree.find(node->second.parent);
            }
            return false;
        }

        // whether the game plays a magazine coming out: mods name that sound in their own words
        [[nodiscard]] bool hasMagazineOutSound() const
        {
            const auto says = [](const std::string_view sound, const auto& words) {
                return std::ranges::any_of(words, [&](const std::string_view word) {
                    return !std::ranges::search(sound, word, [](const unsigned char x, const unsigned char y) {
                        return std::tolower(x) == y;
                    }).empty();
                });
            };
            static constexpr std::array<std::string_view, 2> WHAT{ "mag", "clip" };
            static constexpr std::array<std::string_view, 5> LEAVES_GUN{ "out", "remov", "eject", "drop", "release" };
            return std::ranges::any_of(_rec.events, [&](const auto& events) {
                return std::ranges::any_of(events, [&](const std::string& e) {
                    return startsWith(e, "SoundPlay|") && says(std::string_view(e).substr(10), WHAT) && says(std::string_view(e).substr(10), LEAVES_GUN);
                });
            });
        }

        // whether a magazine goes out of the gun, rather than being a breech that opens
        [[nodiscard]] bool isTakenOut(const Part& part) const
        {
            return part.reach > LEAVES || (_magOut && part.reach > (std::max)(LEAVES_SMALL, LEAVES_SIZE * part.radius));
        }

        // the frames a part comes into sight in
        [[nodiscard]] static std::vector<std::size_t> shownAt(const Part& part)
        {
            std::vector<std::size_t> shown;
            for (std::size_t i = 1; i < part.states.size(); ++i) {
                if (part.states[i - 1].hidden && !part.states[i].hidden) {
                    shown.push_back(i);
                }
            }
            return shown;
        }

        // the round a gun loaded one at a time is given (shells into a tube): a magazine part brought in, put out of sight
        // and brought in again; empty for a gun loaded another way
        [[nodiscard]] std::string findRound() const
        {
            std::string best;
            std::size_t most = ROUNDS_SHOWN - 1;
            for (const auto& [name, part] : _parts) {
                if (const auto times = shownAt(part).size(); isMagazineNode(name) && part.radius > NO_MESH && times > most) {
                    most = times;
                    best = name;
                }
            }
            return best;
        }

        // a round brought into sight, carried to the gun and put out of sight there
        struct Arrival
        {
            std::string name;
            std::size_t shown, gone;
        };

        // the rounds of a gun whose animation has a part for each (a handful of shells): brought in by the hand and gone into
        // the gun one after another at one place, in time; fewer than two for a gun loaded another way
        [[nodiscard]] std::vector<Arrival> findRoundParts() const
        {
            std::vector<Arrival> all;
            for (const auto& [name, part] : _parts) {
                if (!isMagazineNode(name) || part.radius <= NO_MESH) {
                    continue;
                }
                for (const auto shown : shownAt(part)) {
                    auto gone = shown;
                    float carried = 0.0f;
                    while (gone + 1 < _count && !part.states[gone + 1].hidden) {
                        ++gone;
                        carried += dist(part.handles[gone], part.handles[gone - 1]);
                    }
                    if (gone + 1 < _count && carried > ROUND_CARRIED) {
                        all.push_back({ name, shown, gone });
                    }
                }
            }
            std::ranges::sort(all, {}, &Arrival::gone);
            std::vector<Arrival> best;
            for (std::size_t i = 0; i < all.size(); ++i) {
                const auto& place = _parts.at(all[i].name).handles[all[i].gone];
                std::vector<Arrival> group{ all[i] };
                for (std::size_t k = i + 1; k < all.size(); ++k) {
                    if (dist(_parts.at(all[k].name).handles[all[k].gone], place) < ROUND_NEAR && at(all[k].gone) - at(group.back().gone) > ROUND_APART) {
                        group.push_back(all[k]);
                    }
                }
                if (group.size() > best.size()) {
                    best = std::move(group);
                }
            }
            if (best.size() > ROUNDS_SHOWN && intoChamber(best[0].shown, best[1].shown)) {
                best.erase(best.begin());
            }
            return best;
        }

        // whether a round brought at one frame, the next at another, is put in while the bolt or the pump is open, which then
        // shuts: it goes into the chamber (chamberFirst)
        [[nodiscard]] bool intoChamber(const std::size_t brought, const std::size_t next) const
        {
            return std::ranges::any_of(_parts, [&](const auto& other) {
                return !isMagazineNode(other.first) && other.second.reach >= MOVES && openness(other.second, brought) > 0.5f && openness(other.second, next) < 0.35f;
            });
        }

        void stepsByRoundParts(const std::vector<Arrival>& rounds)
        {
            const auto& first = rounds.front();
            stepsAroundRounds(first.name, first.shown, rounds.back().gone, portOf(first.name, first.shown, _count));
        }

        void stepsByRounds(const std::string& round)
        {
            const auto& part = _parts.at(round);
            auto shown = shownAt(part);
            if (shown.size() > ROUNDS_SHOWN && intoChamber(shown[0], shown[1])) {
                shown.erase(shown.begin());
            }
            const auto from = shown.front();
            // the last one is in where it goes out of sight, or comes to rest
            auto to = shown.back();
            while (to + 1 < _count && !part.states[to + 1].hidden && (to == shown.back() || dist(part.handles[to + 1], part.handles[to]) > FRAME_MOVES)) {
                ++to;
            }
            stepsAroundRounds(round, from, to, portOf(round, from, shown[1]));
        }

        // what is opened first, then the rounds, each by hand, then what is worked after them (a pump, a lever, a bolt)
        void stepsAroundRounds(const std::string& round, const std::size_t from, const std::size_t to, const Point& port)
        {
            // a flap or a follower each round pushes aside moves with every one of them: not a step
            std::set<std::string> others;
            for (const auto& [name, other] : _parts) {
                const auto during = std::ranges::count_if(other.runs, [&](const Run& run) {
                    return run.first >= from && run.last <= to;
                });
                // with rounds put in fast it never comes to rest between them: one long run
                std::size_t moving = 0;
                for (const auto& run : other.runs) {
                    const auto first = (std::max)(run.first, from);
                    const auto last = (std::min)(run.last, to);
                    moving += last > first ? last - first : 0;
                }
                if (isMagazineNode(name) || isUnder(name, round) || during >= 2 || moving * 2 > to - from) {
                    others.insert(name);
                }
            }
            stepsByMotion(others);
            std::erase_if(_steps, [&](const Step& s) {
                return s.t1 > at(from) + MERGE && s.t0 < at(to) - MERGE;
            });
            markClosing();

            Step load{ "insert", "", at(from), at(to), { port } };
            load.flags["load"] = true;
            load.flags["each"] = true;
            load.flags["round"] = round;
            const auto after = std::ranges::find_if(_steps, [&](const Step& s) {
                return s.t0 >= at(to) - MERGE;
            });
            // the part worked after the rounds does the bolt's work, under whatever name
            for (auto s = after; s != _steps.end(); ++s) {
                if (s->driver != BOLT) {
                    s->flags["cycles"] = true;
                }
            }
            const auto first = _steps.insert(after, std::move(load)) - _steps.begin();
            markSprings();
            chamberFirst(static_cast<std::size_t>(first));
        }

        // an empty gun's bolt or pump worked open and shut before the rounds: the first one is put straight into the chamber
        void chamberFirst(const std::size_t rounds)
        {
            for (std::size_t k = 1; k < rounds; ++k) {
                auto& opens = _steps[k - 1];
                auto& closes = _steps[k];
                if (opens.driver != closes.driver || opens.has("closes") || !closes.has("closes") || closes.t0 - opens.t1 < LOAD_GAP) {
                    continue;
                }
                if (opens.driver != BOLT) {
                    opens.flags["cycles"] = true;
                    closes.flags["cycles"] = true;
                }
                const auto from = frameAt(opens.t1);
                const auto to = frameAt(closes.t0);
                for (const auto* parts : { &_parts, &_jumpers }) {
                    for (const auto& [name, part] : *parts) {
                        if (!isMagazineNode(name) || part.radius <= NO_MESH) {
                            continue;
                        }
                        auto seen = from;
                        while (seen < to && (part.states[seen].hidden || dist(part.handles[seen], part.handles[0]) < LEAVES_SMALL)) {
                            ++seen;
                        }
                        if (seen + 1 < to) {
                            Step chamber{ "insert", "", opens.t1, closes.t0, { portOf(name, seen, to) } };
                            chamber.flags["load"] = true;
                            _steps.insert(_steps.begin() + static_cast<std::ptrdiff_t>(k), std::move(chamber));
                            return;
                        }
                    }
                }
            }
        }

        // where a round goes in: its mesh's middle where the hand slows down, at the port, before it's pushed on to its place
        [[nodiscard]] Point portOf(const std::string& round, const std::size_t from, const std::size_t next) const
        {
            const auto& part = partOf(round);
            auto in = from;
            while (in + 1 < next && !part.states[in + 1].hidden) {
                ++in;
            }
            const auto places = meshPlaces(round);
            auto port = in;
            float slowest = std::numeric_limits<float>::max();
            for (auto i = from + 1; i < in; ++i) {
                const float speed = dist(places[i], places[i - 1]) / (std::max)(at(i) - at(i - 1), 1e-3f);
                if (dist(places[i], places[in]) >= PORT_FROM_SEAT && speed < slowest) {
                    slowest = speed;
                    port = i;
                }
            }
            return places[port];
        }

        // the largest mesh a part carries, not those kept out of sight far from it; end() for none
        [[nodiscard]] std::map<std::string, Node>::const_iterator ownMesh(const std::string& name) const
        {
            auto best = _rec.tree.end();
            const auto& carrier = _rec.tracks.at(name)[_first];
            for (auto it = _rec.tree.begin(); it != _rec.tree.end(); ++it) {
                const auto& [mesh, node] = *it;
                const auto track = _rec.tracks.find(mesh);
                if (node.radius <= NO_MESH || (best != _rec.tree.end() && node.radius <= best->second.radius) || track == _rec.tracks.end() || !carrier || !track->second[_first] ||
                    !isUnder(mesh, name)) {
                    continue;
                }
                const bool leaf = std::ranges::none_of(_rec.tree, [&](const auto& other) {
                    return other.second.parent == mesh;
                });
                if (leaf && dist(toWeapon(track->second[_first]->pose, node.center), origin(carrier->pose)) < TOO_LARGE) {
                    best = it;
                }
            }
            return best;
        }

        [[nodiscard]] const Part& partOf(const std::string& name) const
        {
            const auto part = _parts.find(name);
            return part != _parts.end() ? part->second : _jumpers.at(name);
        }

        // the middle of a part's own mesh over the window
        [[nodiscard]] std::vector<Point> meshPlaces(const std::string& name) const
        {
            const auto mesh = ownMesh(name);
            if (mesh == _rec.tree.end()) {
                return partOf(name).handles;
            }
            const auto& track = _rec.tracks.at(mesh->first);
            std::vector<Point> places;
            for (std::size_t i = 0; i < _count; ++i) {
                const auto& state = track[_first + i];
                places.push_back(state ? toWeapon(state->pose, mesh->second.center) : places.back());
            }
            return places;
        }

        // the part that is taken out of the gun and put back; empty for a gun loaded another way
        [[nodiscard]] std::string findAmmo() const
        {
            if (const auto mag = _parts.find(std::string(MAGAZINE)); mag != _parts.end()) {
                if (isTakenOut(mag->second)) {
                    return mag->first;
                }
                if (mag->second.turn >= HINGE) {
                    return {}; // a cylinder, a breech, barrels
                }
                // shown out by its pieces, itself only pulled free (a fusion core)
                if (mag->second.reach >= MOVES && std::ranges::any_of(_parts, [&](const auto& other) {
                        return other.second.radius > NO_MESH && other.second.reach > LEAVES && isUnder(other.first, MAGAZINE);
                    })) {
                    return mag->first;
                }
            }
            std::string best;
            std::size_t first = std::numeric_limits<std::size_t>::max();
            for (const auto& [name, part] : _parts) {
                if (name == BOLT || rides(name) || part.radius <= NO_MESH || part.reach <= LEAVES || part.runs.empty() || seatedAgain(part) == 0) {
                    continue;
                }
                // moved only once the gun is loaded: a spent case thrown out
                if (_magIn && at(part.runs.front().first) > *_magIn) {
                    continue;
                }
                if (part.runs.front().first < first) {
                    first = part.runs.front().first;
                    best = name;
                }
            }
            return best;
        }

        [[nodiscard]] static std::size_t farthest(const Part& part)
        {
            std::size_t far = 0;
            for (std::size_t i = 1; i < part.handles.size(); ++i) {
                if (dist(part.handles[i], part.handles[0]) > dist(part.handles[far], part.handles[0])) {
                    far = i;
                }
            }
            return far;
        }

        // the frame a part is back at its seat after it was farthest; 0 if it doesn't come back
        [[nodiscard]] static std::size_t seatedAgain(const Part& part)
        {
            const auto far = farthest(part);
            std::size_t best = far;
            for (std::size_t i = far; i < part.handles.size(); ++i) {
                const float d = dist(part.handles[i], part.handles[0]);
                if (d < dist(part.handles[best], part.handles[0]) - 0.02f) {
                    best = i;
                }
                if (d < (std::max)(0.1f, SEATED * part.reach)) {
                    return i;
                }
            }
            return dist(part.handles[best], part.handles[0]) < 3.0f ? best : 0;
        }

        [[nodiscard]] Step makeStep(const std::string& kind, const std::string& driver, const std::size_t first, const std::size_t last) const
        {
            const auto& handles = _parts.at(driver).handles;
            return { kind, driver, at(first), at(last), { handles.begin() + static_cast<std::ptrdiff_t>(first), handles.begin() + static_cast<std::ptrdiff_t>(last) + 1 } };
        }

        // the moves of a run: cut in two where the part turns back
        [[nodiscard]] static std::vector<Run> movesOf(const Part& part, const Run& run)
        {
            std::size_t far = run.first;
            for (std::size_t i = run.first; i <= run.last; ++i) {
                if (dist(part.handles[i], part.handles[run.first]) > dist(part.handles[far], part.handles[run.first])) {
                    far = i;
                }
            }
            std::vector<Run> moves;
            if (far > run.first && far < run.last && dist(part.handles[far], part.handles[run.first]) > MOVES && dist(part.handles[far], part.handles[run.last]) > MOVES) {
                moves = { { run.first, far }, { far, run.last } };
            } else {
                moves = { run };
            }
            std::erase_if(moves, [&](const Run& move) {
                float travel = 0.0f;
                for (std::size_t i = move.first + 1; i <= move.last; ++i) {
                    travel += dist(part.handles[i], part.handles[i - 1]);
                }
                return travel < MOVES && angleBetween(part.states[move.first].pose, part.states[move.last].pose) < BOLT_TURNS;
            });
            return moves;
        }

        // how far a part is from its rest at a frame, as a share of the farthest it gets, turning and sliding alike
        [[nodiscard]] static float openness(const Part& part, const std::size_t frame)
        {
            float slide = part.reach >= MOVES ? dist(part.handles[frame], part.handles[0]) / part.reach : 0.0f;
            // home and beyond: it was on its way out already when the recording began
            if (part.turn < BOLT_TURNS && dot(sub(part.handles[frame], part.handles[0]), sub(part.handles[farthest(part)], part.handles[0])) < 0.0f) {
                slide = 0.0f;
            }
            const float turn = part.turn >= BOLT_TURNS ? angleBetween(part.states[frame].pose, part.states[0].pose) / part.turn : 0.0f;
            return (std::max)(slide, turn);
        }

        void stepsByRole(const std::string& ammo)
        {
            const auto& part = _parts.at(ammo);
            const auto far = farthest(part);
            const auto seat = seatedAgain(part);
            if (seat == 0 || part.runs.empty()) {
                return;
            }
            // it leaves in the run that takes it past half of the way out, and comes in with the last rest before it seats
            const float half = 0.5f * (std::min)(part.reach, LEAVES);
            std::size_t out = 0;
            while (out < far && dist(part.handles[out], part.handles[0]) < half) {
                ++out;
            }
            std::size_t leaves = 0;
            for (const auto& run : part.runs) {
                if (run.first <= out) {
                    leaves = run.first;
                }
            }
            std::size_t comes = far;
            for (const auto& run : part.runs) {
                if (run.first > far && run.first < seat && dist(part.handles[run.first], part.handles[0]) >= half) {
                    comes = run.first;
                }
            }
            if (comes >= seat || far <= leaves) {
                return;
            }
            _steps.push_back(makeStep("eject", ammo, leaves, far));
            _steps.push_back(makeStep("insert", ammo, comes, seat));

            const auto bolt = findBolt(ammo, seat);
            if (!bolt.empty()) {
                boltSteps(bolt, leaves, seat);
            }
            for (const auto& [name, other] : _parts) {
                // one shown only for a while is a magazine or a round the hand brings, not a latch
                if (name != ammo && name != bolt && name != BOLT && !isMagazineNode(name) && !rides(name) && !other.hides && !other.states[0].hidden) {
                    latchSteps(name, other, leaves, seat);
                }
            }
            std::ranges::stable_sort(_steps, {}, &Step::t0);
        }

        // the bolt, the charging handle or the slide: WeaponBolt, or on a gun whose reload leaves that alone the part that
        // slides back along the barrel and is home again after the magazine is in; empty for none
        [[nodiscard]] std::string findBolt(const std::string& ammo, const std::size_t seat) const
        {
            if (ammo == BOLT || _parts.contains(std::string(BOLT))) {
                return ammo == BOLT ? std::string() : std::string(BOLT);
            }
            std::string best;
            float most = BOLT_SLIDES;
            for (const auto& [name, part] : _parts) {
                if (name == ammo || isMagazineNode(name) || rides(name) || part.hides || part.states[0].hidden || part.turn >= BOLT_TURNS || part.reach < most ||
                    part.reach > LEAVES || part.runs.empty() || part.runs.back().last <= seat || openness(part, part.states.size() - 1) > 0.35f) {
                    continue;
                }
                const auto back = sub(part.handles[farthest(part)], part.handles[0]);
                if (-back[1] >= BOLT_STRAIGHT * length(back)) {
                    most = part.reach;
                    best = name;
                }
            }
            return best;
        }

        void boltSteps(const std::string& name, const std::size_t leaves, const std::size_t seat)
        {
            const auto& bolt = _parts.at(name);
            const auto before = _steps.size();
            for (const auto& run : bolt.runs) {
                if (run.first + 1 >= seat) {
                    for (const auto& move : movesOf(bolt, run)) {
                        auto step = makeStep("move", name, move.first, move.last);
                        if (openness(bolt, move.last) < 0.35f && openness(bolt, move.first) > 0.5f) {
                            step.flags["closes"] = true;
                            if (bolt.turn < BOLT_TURNS) {
                                step.flags["springs"] = true;
                            }
                        }
                        _steps.push_back(std::move(step));
                    }
                } else if (run.last <= leaves + 6 && openness(bolt, run.last) > 0.5f && openness(bolt, seat) > 0.5f && (run.first < leaves || bolt.turn >= BOLT_TURNS)) {
                    // opened first, and open until the ammo is in. One that starts with the ammo and only slides is a pistol's
                    // slide, which is back because the gun is empty
                    _steps.push_back(makeStep("move", name, run.first, run.last));
                    _boltFirst = _boltFirst || at(run.first) > _start + BOLT_BY_HAND;
                }
            }
            // the reload takes a WeaponBolt for the bolt by its name, another part by this
            for (auto i = before; name != BOLT && i < _steps.size(); ++i) {
                _steps[i].flags["cycles"] = true;
            }
        }

        void latchSteps(const std::string& name, const Part& latch, const std::size_t leaves, const std::size_t seat)
        {
            if (latch.turn < LATCH_TURNS && latch.reach < LATCH_SLIDES) {
                return;
            }
            const Run* opens = nullptr;
            const Run* closes = nullptr;
            for (const auto& run : latch.runs) {
                if (run.first <= leaves && run.last <= leaves + 6 && openness(latch, run.last) > 0.5f) {
                    opens = &run;
                }
                if (run.first > seat && at(run.first) >= at(seat) + LATCH_AFTER && openness(latch, run.first) > 0.5f && openness(latch, run.last) < 0.35f) {
                    closes = &run;
                }
            }
            if (!opens || !closes) {
                return;
            }
            _steps.push_back(makeStep("move", name, opens->first, opens->last));
            if (latch.turn >= LATCH_TURNS) {
                _covers.insert(name);
            }
            auto shut = makeStep("move", name, closes->first, closes->last);
            shut.flags["closes"] = true;
            if (latch.turn >= LATCH_TURNS) {
                shut.flags["slap"] = true;
            }
            _steps.push_back(std::move(shut));
        }

        // a cylinder, a breech or barrels on a hinge, the loose rounds put in while it is open
        void stepsByHinge()
        {
            const auto found = _parts.find(std::string(MAGAZINE));
            if (found == _parts.end() || found->second.turn < HINGE) {
                return;
            }
            const auto& hinge = found->second;
            const Run* opens = nullptr;
            const Run* closes = nullptr;
            for (const auto& run : hinge.runs) {
                if (!opens && openness(hinge, run.first) < 0.35f && openness(hinge, run.last) > 0.5f) {
                    opens = &run;
                } else if (opens && openness(hinge, run.first) > 0.5f && openness(hinge, run.last) < 0.35f) {
                    closes = &run;
                    break;
                }
            }
            if (!opens || !closes || at(closes->first) - at(opens->last) < LOAD_GAP) {
                return;
            }
            _steps.push_back(makeStep("move", found->first, opens->first, opens->last));
            _steps.back().flags["opens"] = true;
            Step load{ "insert", "", at(opens->last), at(closes->first), { origin(hinge.states[opens->last].pose) } };
            load.flags["load"] = true;
            _steps.push_back(std::move(load));
            _steps.push_back(makeStep("move", found->first, closes->first, closes->last));
            _steps.back().flags["closes"] = true;
        }

        // when the game's sound says the ammo goes in
        void findMagIn()
        {
            for (std::size_t i = 0; i < _rec.events.size() && !_magIn; ++i) {
                for (const auto& e : _rec.events[i]) {
                    if (startsWith(e, "SoundPlay|") && e.find("Cloth") == std::string::npos && (e.find("MagIn") != std::string::npos || e.find("Magin") != std::string::npos)) {
                        _magIn = _rec.times[i];
                    }
                }
            }
        }

        // cut where the parts that lead their chains start, stop and turn back; each piece is the part's that travels most
        void stepsByMotion(const std::set<std::string>& ignored = {})
        {
            std::vector<std::string> drivers;
            for (const auto& [name, part] : _parts) {
                if (part.reach >= MOVES && !rides(name) && !ignored.contains(name)) {
                    drivers.push_back(name);
                }
            }
            std::set<std::size_t> cuts;
            for (const auto& name : drivers) {
                const auto& part = _parts.at(name);
                for (const auto& run : part.runs) {
                    for (const auto& move : movesOf(part, run)) {
                        cuts.insert(move.first);
                        cuts.insert(move.last);
                    }
                }
            }
            std::vector<std::size_t> bounds;
            for (const auto cut : cuts) {
                // near ones are one, unless a part went a whole move between them, in a slow frame
                if (bounds.empty() || at(cut) - at(bounds.back()) >= MERGE || std::ranges::any_of(drivers, [&](const std::string& name) {
                        return dist(_parts.at(name).handles[cut], _parts.at(name).handles[bounds.back()]) > BOLT_SLIDES;
                    })) {
                    bounds.push_back(cut);
                }
            }
            for (std::size_t k = 0; k + 1 < bounds.size(); ++k) {
                const auto a = bounds[k];
                const auto b = bounds[k + 1];
                std::string best;
                float most = 0.0f;
                for (const auto& name : drivers) {
                    const auto& handles = _parts.at(name).handles;
                    float travel = 0.0f;
                    for (auto i = a + 1; i <= b; ++i) {
                        travel += dist(handles[i], handles[i - 1]);
                    }
                    // the rounds carried through the air by the animation's hand aren't a part of the gun it works
                    const bool carried = name != MAGAZINE && isMagazineNode(name) && _parts.at(name).reach > LEAVES;
                    if (travel >= MOVES && travel > most && !carried) {
                        most = travel;
                        best = name;
                    }
                }
                if (best.empty() || at(b) - at(a) < SHORTEST) {
                    continue;
                }
                auto step = makeStep("move", best, a, b);
                if (!_steps.empty() && _steps.back().driver == best && std::abs(_steps.back().t1 - step.t0) < 1e-6f) {
                    // going on, one step; turned back the way it came, another. A crank goes round in one
                    auto& last = _steps.back();
                    const auto before = sub(last.path.back(), last.path.front());
                    const auto after = sub(step.path.back(), step.path.front());
                    const bool back = dot(before, after) < -0.5f * length(before) * length(after);
                    if (const auto round = turning(_parts.at(best), frameAt(last.t0), b); !back || (round && round->swept >= 150.0f)) {
                        last.t1 = step.t1;
                        last.path.insert(last.path.end(), step.path.begin() + 1, step.path.end());
                        continue;
                    }
                }
                _steps.push_back(std::move(step));
            }
        }

        void markClosing()
        {
            for (auto& s : _steps) {
                const auto& rest = _parts.at(s.driver).handles[0];
                const float from = dist(s.path.front(), rest);
                if (from > MOVES && dist(s.path.back(), rest) < 0.35f * from) {
                    s.flags["closes"] = true;
                }
            }
        }

        // a bolt that slides goes home by its spring, whatever way the gun is loaded
        void markSprings()
        {
            bool loaded = false;
            for (auto& s : _steps) {
                loaded = loaded || s.kind == "insert";
                if (loaded && s.driver == BOLT && s.has("closes") && _parts.at(s.driver).turn < BOLT_TURNS) {
                    s.flags["springs"] = true;
                }
            }
        }

        [[nodiscard]] std::size_t frameAt(const float t) const
        {
            std::size_t best = 0;
            for (std::size_t i = 1; i < _count; ++i) {
                if (std::abs(at(i) - t) < std::abs(at(best) - t)) {
                    best = i;
                }
            }
            return best;
        }

        // loose rounds have no part that brings them: they go in while the gun is open, in the gap between the steps with
        // the game's MagIn sound, else the longest, there where the last part opened (its hinge, its crane)
        void addLoad()
        {
            if (_steps.empty() || _rec.header.value("capacity", 0) <= 0) {
                return;
            }
            std::optional<std::size_t> chosen;
            const auto gap = [&](const std::size_t k) {
                return std::pair{ _steps[k].t1, k + 1 < _steps.size() ? _steps[k + 1].t0 : (std::max)(_stop, _steps[k].t1) };
            };
            // before any step: rounds pushed through a loading gate, the lever worked after them
            if (_magIn && *_magIn < _steps.front().t0) {
                const auto mag = _rec.tracks.find(std::string(MAGAZINE));
                const auto& state = mag != _rec.tracks.end() ? mag->second[_first] : std::nullopt;
                Step load{ "insert", "", _start, _steps.front().t0, { state ? origin(state->pose) : _steps.front().path.front() } };
                load.flags["load"] = true;
                _steps.insert(_steps.begin(), std::move(load));
                return;
            }
            for (std::size_t k = 0; k < _steps.size() && _magIn && !chosen; ++k) {
                if (const auto [a, b] = gap(k); a - 0.06f <= *_magIn && *_magIn <= b + 0.06f) {
                    chosen = k;
                }
            }
            const bool bySound = chosen.has_value();
            for (std::size_t k = 0; k < _steps.size() && !bySound; ++k) {
                if (!chosen || gap(k).second - gap(k).first > gap(*chosen).second - gap(*chosen).first) {
                    chosen = k;
                }
            }
            if (!chosen) {
                return;
            }
            const auto [a, b] = gap(*chosen);
            if (b - a < LOAD_GAP) {
                return;
            }
            Step load{ "insert", "", a, b, { origin(_parts.at(_steps[*chosen].driver).states[frameAt(a)].pose) } };
            load.flags["load"] = true;
            _steps.insert(_steps.begin() + static_cast<std::ptrdiff_t>(*chosen) + 1, std::move(load));
        }

        struct Turning
        {
            Point pivot{};
            Point axis{};
            float swept = 0.0f;
        };

        // a part that turns about its own origin over the frames (a hinge, a crank), rather than sliding
        [[nodiscard]] static std::optional<Turning> turning(const Part& part, const std::size_t first, const std::size_t last)
        {
            Turning t{ .pivot = origin(part.states[first].pose) };
            std::vector<Point> arms;
            for (auto i = first; i <= last; ++i) {
                if (dist(origin(part.states[i].pose), t.pivot) > MOVES) {
                    return std::nullopt;
                }
                arms.push_back(sub(part.handles[i], t.pivot));
            }
            for (std::size_t i = 1; i < arms.size(); ++i) {
                const auto c = cross(arms[i - 1], arms[i]);
                t.axis = { t.axis[0] + c[0], t.axis[1] + c[1], t.axis[2] + c[2] };
            }
            const float norm = length(t.axis);
            if (norm < 1e-6f) {
                return std::nullopt;
            }
            t.axis = { t.axis[0] / norm, t.axis[1] / norm, t.axis[2] / norm };
            const auto flat = [&](const Point& u) {
                const float d = dot(u, t.axis);
                return Point{ u[0] - d * t.axis[0], u[1] - d * t.axis[1], u[2] - d * t.axis[2] };
            };
            for (std::size_t i = 1; i < arms.size(); ++i) {
                const auto u = flat(arms[i - 1]);
                const auto v = flat(arms[i]);
                if (const float size = length(u) * length(v); size > 1e-6f) {
                    t.swept += degrees(dot(u, v) / size);
                }
            }
            return t;
        }

        // parts the hand works in one motion (a bolt and the rod it is pulled by, a cover in two pieces) are one step: every part is
        // posed by the recording's time, so the one that is left moves the others too
        void mergeTogether()
        {
            const auto partner = [&](const Step& s, const std::string& other) {
                return std::ranges::find_if(_steps, [&](const Step& o) {
                    const float both = (std::min)(s.t1, o.t1) - (std::max)(s.t0, o.t0);
                    const float shorter = (std::min)(s.t1 - s.t0, o.t1 - o.t0);
                    const float longer = (std::max)(s.t1 - s.t0, o.t1 - o.t0);
                    const bool together = std::abs(o.t0 - s.t0) <= MERGE && both >= TOGETHER * shorter;
                    // or one goes on within the other: a handle that is unfolded, pulls the bolt and folds back
                    const bool within = both >= WITHIN * shorter && shorter >= WITHIN_LEAST * longer;
                    return o.kind == "move" && o.driver == other && o.has("closes") == s.has("closes") && (together || within);
                });
            };
            std::vector<std::string> drivers;
            for (const auto& s : _steps) {
                if (s.kind == "move" && _parts.contains(s.driver) && !isMagazineNode(s.driver) && std::ranges::find(drivers, s.driver) == drivers.end()) {
                    drivers.push_back(s.driver);
                }
            }
            // the bolt first, else the one that goes farthest
            std::ranges::sort(drivers, [&](const std::string& a, const std::string& b) {
                return (a == BOLT) != (b == BOLT) ? a == BOLT : _parts.at(a).reach > _parts.at(b).reach;
            });
            for (std::size_t i = 0; i < drivers.size(); ++i) {
                for (std::size_t k = drivers.size(); k-- > i + 1;) {
                    const auto same = [&](const std::string& a, const std::string& b) {
                        return std::ranges::all_of(_steps, [&](const Step& s) {
                            return s.kind != "move" || s.driver != a || partner(s, b) != _steps.end();
                        });
                    };
                    if (!same(drivers[k], drivers[i]) || !same(drivers[i], drivers[k])) {
                        continue;
                    }
                    for (const auto& s : _steps) {
                        if (s.kind != "move" || s.driver != drivers[k]) {
                            continue;
                        }
                        auto& kept = *partner(s, drivers[i]);
                        auto whole = makeStep("move", kept.driver, frameAt((std::min)(kept.t0, s.t0)), frameAt((std::max)(kept.t1, s.t1)));
                        whole.flags = kept.flags;
                        for (const auto& [flag, value] : s.flags.items()) {
                            if (!whole.flags.contains(flag) && !(flag == "slap" && whole.driver == BOLT)) {
                                whole.flags[flag] = value;
                            }
                        }
                        kept = std::move(whole);
                    }
                    std::erase_if(_steps, [&](const Step& s) {
                        return s.kind == "move" && s.driver == drivers[k];
                    });
                    drivers.erase(drivers.begin() + static_cast<std::ptrdiff_t>(k));
                }
            }
        }

        // a hinge that swings open onto the loading falls open by itself, as when its latch is pressed
        void markOpening()
        {
            for (std::size_t k = 0; k + 1 < _steps.size(); ++k) {
                auto& s = _steps[k];
                if (s.kind == "move" && !s.has("closes") && _steps[k + 1].has("load")) {
                    const auto& part = _parts.at(s.driver);
                    if (const auto t = turning(part, frameAt(s.t0), frameAt(s.t1)); t && t->swept >= HINGE) {
                        s.flags["opens"] = true;
                    }
                }
            }
        }

        void markCranks()
        {
            for (auto& s : _steps) {
                if (s.kind == "move" && !s.has("opens") && !s.has("closes")) {
                    if (const auto t = turning(_parts.at(s.driver), frameAt(s.t0), frameAt(s.t1)); t && t->swept >= 150.0f) {
                        s.flags["pivot"] = pointJson(t->pivot, 1e3);
                        s.flags["axis"] = pointJson(t->axis, 1e4);
                        s.flags["degrees"] = rounded(t->swept, 10.0);
                    }
                }
            }
            // charged by a hand crank with nothing put in: the part that goes round, on an axis across the gun
            if (std::ranges::any_of(_steps, [](const Step& s) {
                    return s.kind != "move";
                })) {
                return;
            }
            float most = 300.0f;
            for (const auto& [name, part] : _parts) {
                if (part.reach < MOVES || rides(name)) {
                    continue;
                }
                const auto t = turning(part, 0, _count - 1);
                if (!t || t->swept < most || std::abs(t->axis[1]) > 0.7f || dist(part.handles[0], t->pivot) < 2.0f) {
                    continue;
                }
                most = t->swept;
                _crank = json{ { "driver", name },
                    { "pivot", pointJson(t->pivot, 1e3) },
                    { "axis", pointJson(t->axis, 1e4) },
                    { "handle", pointJson(part.handles[0], 1e3) },
                    { "radius", rounded(dist(part.handles[0], t->pivot), 1e2) },
                    { "swept", rounded(t->swept, 10.0) } };
            }
        }

        // each sound with the step it's of, by its name, else with the nearest in time; once a step
        void addSounds()
        {
            // mods write them in any case (WPNAR15FMagout)
            const auto endsWith = [](const std::string_view text, const std::string_view end) {
                return text.size() >= end.size() && std::ranges::equal(text.substr(text.size() - end.size()), end, [](const unsigned char a, const unsigned char b) {
                    return std::tolower(a) == std::tolower(b);
                });
            };
            for (std::size_t i = 0; i < _rec.events.size(); ++i) {
                const float t = _rec.times[i];
                for (const auto& e : _rec.events[i]) {
                    if (!startsWith(e, "SoundPlay|")) {
                        continue;
                    }
                    const auto sound = e.substr(10);
                    if (sound.find("Idle") != std::string::npos || endsWith(sound, "ReloadStart")) {
                        continue;
                    }
                    const auto fits = [&](const Step& s) {
                        return (endsWith(sound, "MagOut") && s.kind == "eject") || (endsWith(sound, "MagIn") && s.kind == "insert") ||
                               (endsWith(sound, "BoltOpen") && s.kind == "move" && !s.has("closes")) || (endsWith(sound, "BoltClose") && s.has("closes"));
                    };
                    const bool anyFits = std::ranges::any_of(_steps, fits);
                    Step* best = nullptr;
                    const auto away = [&](const Step& s) {
                        return (std::max)({ s.t0 - t, t - s.t1, 0.0f });
                    };
                    for (auto& s : _steps) {
                        if ((!anyFits || fits(s)) && (!best || away(s) < away(*best))) {
                            best = &s;
                        }
                    }
                    auto& sounds = best->flags["sounds"];
                    if (std::ranges::any_of(sounds, [&](const json& other) {
                            return other.at("sound") == sound;
                        })) {
                        continue;
                    }
                    float where = std::clamp((t - best->t0) / (std::max)(best->t1 - best->t0, 1e-3f), 0.0f, 1.0f);
                    if (best->kind == "insert") {
                        where = (std::max)(where, 0.95f); // as it seats
                    }
                    sounds.push_back({ { "at", rounded(where, 1e3) }, { "sound", sound } });
                }
            }
            for (auto& s : _steps) {
                if (s.flags.contains("sounds") && s.flags["sounds"].is_null()) {
                    s.flags.erase("sounds");
                }
            }
        }

        // every moving part's pose through the reload, kept where it changes, for the gun to show each moment
        [[nodiscard]] json posesJson() const
        {
            json poses = json::object();
            std::set<std::string> drivers;
            for (const auto& s : _steps) {
                drivers.insert(s.driver);
            }
            for (const auto& [name, part] : _parts) {
                if (rides(name) && !part.hides && !drivers.contains(name)) {
                    continue;
                }
                json keys = json::array();
                json last;
                for (std::size_t i = 0; i < _count; ++i) {
                    json values = json::array();
                    for (const float v : part.states[i].pose) {
                        values.push_back(rounded(v, 1e4));
                    }
                    values.push_back(part.states[i].hidden ? 1 : 0);
                    if (values == last && i + 1 < _count) {
                        continue;
                    }
                    last = values;
                    values.insert(values.begin(), rounded(at(i), 1e3));
                    keys.push_back(std::move(values));
                }
                poses[name] = { { "point", pointJson(part.point, 1e3) }, { "keys", std::move(keys) } };
            }
            return poses;
        }

        // the straight line the magazine goes in along, over the last stretch before its seat; else, for one put back out of
        // sight, the line it leaves along; null when neither is one. Where it is out of sight it says nothing
        [[nodiscard]] json slideJson() const
        {
            const auto& part = _parts.at(_ammo);
            std::vector<Point> in;
            for (std::size_t i = seatedAgain(part) + 1; i-- > farthest(part);) {
                if (part.states[i].hidden) {
                    break;
                }
                in.push_back(origin(part.states[i].pose));
            }
            if (auto slide = slideAlong(in, part); !slide.is_null()) {
                return slide;
            }
            std::vector<Point> out;
            for (std::size_t i = 0; i <= farthest(part) && !part.states[i].hidden; ++i) {
                out.push_back(origin(part.states[i].pose));
            }
            if (auto slide = slideAlong(out, part); !slide.is_null()) {
                return slide;
            }
            // a way in that bends: its last straight stretch
            return slideAlong(in, part, true);
        }

        // from the places of a magazine, those nearest its seat first
        [[nodiscard]] static json slideAlong(const std::vector<Point>& places, const Part& part, const bool bends = false)
        {
            const auto rest = origin(part.states.front().pose);
            std::vector<Point> stretch;
            for (const auto& p : places) {
                if (dist(p, rest) >= SLIDE_LENGTH) {
                    break;
                }
                stretch.push_back(p);
            }
            auto line = straight(stretch, rest, SLIDE_OFF_LINE);
            while (bends && line.is_null() && stretch.size() > SLIDE_FRAMES) {
                stretch.pop_back();
                line = straight(stretch, rest, BEND_OFF_LINE);
            }
            return line;
        }

        // the line from the seat to the last of some places, null when it is too short or they are off it
        [[nodiscard]] static json straight(const std::vector<Point>& stretch, const Point& rest, const float offLine)
        {
            const Point out = stretch.empty() ? rest : stretch.back();
            const float slide = dist(out, rest);
            if (slide < SHORTEST_SLIDE || stretch.size() < SLIDE_FRAMES) {
                return nullptr;
            }
            const auto d = sub(out, rest);
            const Point way{ d[0] / slide, d[1] / slide, d[2] / slide };
            for (const auto& p : stretch) {
                const auto v = sub(p, rest);
                const float along = dot(v, way);
                if (dist(v, { along * way[0], along * way[1], along * way[2] }) > offLine) {
                    return nullptr;
                }
            }
            return { { "rest", pointJson(rest, 1e3) }, { "out", pointJson(way, 1e4) }, { "length", rounded(slide, 1e2) } };
        }

        [[nodiscard]] json toJson(const bool changesMagazine) const
        {
            const auto& h = _rec.header;
            json script = vreload::ReloadBuilder::identify(h);
            script.update({ { "ammo", h.value("ammo", "") },
                { "capacity", h.value("capacity", 0) },
                { "magazine", h.value("magazine", "") },
                { "start", rounded(_start, 1e3) },
                { "stop", rounded(_stop, 1e3) },
                { "steps", json::array() },
                { "parts", posesJson() } });
            for (const auto& s : _steps) {
                json step{ { "kind", s.kind }, { "driver", s.driver }, { "t0", rounded(s.t0, 1e3) }, { "t1", rounded(s.t1, 1e3) }, { "path", json::array() } };
                for (const auto& p : s.path) {
                    step["path"].push_back(pointJson(p, 1e2));
                }
                step.update(s.flags);
                script["steps"].push_back(std::move(step));
            }
            if (_crank) {
                script["crank"] = *_crank;
            }
            // a magazine VReload can show and seat is changed by the magazine reload, the bolt worked after it
            if (changesMagazine && !script["magazine"].get<std::string>().empty()) {
                script["magazineReload"] = true;
                if (const auto slide = slideJson(); !slide.is_null()) {
                    script["holds"]["magazine"]["slide"] = slide;
                }
            }
            return script;
        }

        Recording _rec;
        float _start = 0.0f;
        float _stop = 0.0f;
        std::size_t _first = 0; // the window's first frame, and how many it has
        std::size_t _count = 0;
        std::map<std::string, Part> _parts;
        // magazine parts that jump somewhere in the reload: no step is made of one, but it can show a round put into the chamber
        std::map<std::string, Part> _jumpers;
        std::vector<Step> _steps;
        std::optional<float> _magIn;
        bool _magOut = false; // the game plays a magazine coming out
        std::string _ammo; // the part taken out and put back
        // the hand locks the bolt back before the magazine comes out (the AUG): worked step by step, in that order, not by the
        // magazine reload, which drops the magazine at once
        bool _boltFirst = false;
        // those that swing open before the ammo comes out and shut after it: worked in that order too
        std::set<std::string> _covers;
        std::optional<json> _crank;
    };
}

namespace vreload
{
    nlohmann::json ReloadBuilder::identify(const nlohmann::json& header)
    {
        auto id = header.value("formId", "0");
        json gun{ { "gun", header.value("gun", "") } };
        // a mod's gun goes by its plugin and its ID there, wherever that is in the load order (a light plugin's: FExxx, then
        // three digits)
        if (const auto plugin = header.value("plugin", ""); !plugin.empty() && plugin != "Fallout4.esm") {
            gun["plugin"] = plugin;
            if (id.size() == 8) {
                id = id.substr(id.starts_with("FE") ? 5 : 2);
            }
        }
        gun["formId"] = id;
        return gun;
    }

    ReloadBuilder::Result ReloadBuilder::build(std::istream& recording)
    {
        try {
            return Builder(read(recording)).build();
        } catch (const std::exception& e) {
            return { std::nullopt, std::string("the recording can't be read: ") + e.what() };
        }
    }
}
