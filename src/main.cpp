#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/MDTextArea.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/web.hpp>
#include <random>
#include <map>

using namespace geode::prelude;

// Each session is a list of the % where each run ended (100 = beat it)
using Sessions = std::vector<std::vector<int>>;

static std::string levelKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (id > 0) return "level-" + std::to_string(id);
    return "local-" + std::string(level->m_levelName);
}

static Sessions load(GJGameLevel* level) {
    return Mod::get()->getSavedValue<Sessions>(levelKey(level));
}

static int setting(char const* key) {
    return static_cast<int>(Mod::get()->getSettingValue<int64_t>(key));
}

struct Coach { char const* id; char const* name; char const* bio; std::vector<char const*> lines; };
static const Coach COACHES[] = {
    {"Zoink", "Zoink", "Hi, im Zoink. Pick me to improve your skill.", {"Find one click pattern that works, then use the same one every time.", "Cut extra clicks. The simplest path through a part is the easiest to repeat.", "Pass a hard part five times in a row before you link it."}},
    {"Doggie", "Doggie", "Hi, im Doggie. Pick me to improve your CPS and Skill.", {"After a rough death, take one breath and name what went wrong. Then go again.", "Grind in short blocks. Ten focused runs, then a quick break.", "Count progress, not fails. A part you pass more often is a win."}},
    {"Conix", "Conix", "Hi, im conix.", {"Tilted? Shake out your hands, then LOCK IN for five more!", "Turn your choke spot into a mini game. Pass it three times and celebrate!", "Stuck? Change one thing only, click timing or where you look, and test it!"}},
    {"Denni", "Denni", "Hi, im Denni. Pick me to learn the best pre practicing skills of all time.", {"Pick a visual or a beat just before the hard click and use it as your cue.", "Watch the part slowly in practice mode before you try it at full speed.", "Look a little ahead of your icon so the next move never surprises you."}},
    {"Trick", "Trick", "Hey I'm Trick, Former Top 1 Player.", {"Practice from 50% to the end, so the finish feels familiar.", "Set one goal for this session before you press play.", "If your runs keep getting worse, stop for ten minutes."}},
    {"Wpopoff", "Wpopoff", "Hey, I'm Wpopoff. 2nd Best Player Currently.", {"Decide on your click before the part arrives, then commit to it.", "Hesitating on a fast part? Drill its entry until you go in without thinking.", "Start your session with an easy level to warm up your speed."}},
    {"Diamond", "Diamond", "Hey, I'm Diamond. I verified Sakupen Circles.", {"Nervous? Slow breath out. Eyes on icon, not percent.", "Hands tight? Relax fingers. Then click.", "Think only about next part. Not the finish."}},
    {"Cursed", "Cursed", "Hey, I'm Cursed. Verifier of the Nerfed Top 1 ILL Subsuming Vortex.", {"Note whether you die clicking early or late, and adjust only that.", "Use hitboxes in practice mode to see exactly what you're hitting.", "Fix the entry first. A bad angle going in ruins the whole part."}},
};

// The coach's picture, or nullptr if the file isn't in the mod
static CCSprite* portrait(Coach const& c) {
    auto file = fmt::format("{}/{}.png", Mod::get()->getID(), c.id);
    auto img = CCSprite::create(file.c_str());
    // missing files can come back as a fallback sprite, so check the real path too
    bool found = img && CCFileUtils::get()->isFileExist(
        CCFileUtils::get()->fullPathForFilename(file.c_str(), false)
    );
    if (!found) log::warn("Missing coach image: {}", file);
    return found ? img : nullptr;
}

static std::string randomLine(Coach const& c) {
    static std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<size_t> pick(0, c.lines.size() - 1);
    return c.lines[pick(rng)];
}

static Coach const& currentCoach() {
    auto id = Mod::get()->getSavedValue<std::string>("coach", "ace");
    for (auto& c : COACHES) if (id == c.id) return c;
    return COACHES[0];
}

// How each coach talks, in the same order as COACHES
struct Voice { char const* greet; char const* drill; char const* cheer; char const* best; char const* chat; };
static const Voice VOICES[] = {
    {"Zoink here. Which part, and what game mode?", "Keep it simple.", "Use one click pattern until it's automatic.", "New best. Now make it consistent.", "Repeat what works."},
    {"Hey, it's Doggie! Where's it beating you?", "Let's grind it smart.", "Breathe after each death and fix one thing at a time.", "NEW BEST! Your practice is paying off!", "Take breaks, then get back in."},
    {"BRO, I got you! What part's cooking you?", "Okay, LOCK IN.", "Change one thing at a time so you know what worked.", "NEW BEST?! WE ARE SO BACK!", "One part at a time, let's go!"},
    {"Denni here. Which part feels out of sync?", "Find your cue.", "Pick a visual or beat for each hard click.", "New best. Note what felt right.", "Look ahead and feel the rhythm."},
    {"Trick here. Tell me your percent and the mode.", "Let's build it up.", "Pass it from a start pos, then link it from earlier.", "New best. Now set the next goal.", "Small goals, steady progress."},
    {"wPopoff! What's making you hesitate?", "Commit to it.", "Know your next click early, then go for it.", "NEW BEST! Keep that energy!", "Trust your practice."},
    {"Diamond here. Tell problem.", "Focus.", "Watch icon. Breathe slow. One part at a time.", "New best. Good. Stay calm.", "Breathe, then try."},
    {"Cursed here. Where exactly, and early or late?", "Be precise.", "Find the one click that fails and adjust its timing.", "New best. Now tighten the next weak spot.", "Test one change at a time."},
};

static Voice const& voiceOf(Coach const& c) {
    return VOICES[&c - COACHES];
}

// Where to practice. No start pos needed when the hard part is at the beginning.
static std::string spot(int from, int to) {
    if (from <= 0) return fmt::format("Start from the beginning and pass {}% five times in a row.", to);
    return fmt::format("Set a start pos at {}% and pass {}% five times in a row.", from, to);
}

static std::string report(GJGameLevel* level) {
    auto sessions = load(level);
    int ends[21] = {};   // 5% sections, slot 20 = completions
    int total = 0, best = 0;
    for (auto& s : sessions) {
        for (int p : s) {
            ends[std::clamp(p / 5, 0, 20)]++;
            best = std::max(best, p);
            total++;
        }
    }
    int minRuns = setting("min-runs");
    if (total < minRuns) {
        return fmt::format("Only {} runs so far. Play at least {} from 0% so I can spot a pattern.", total, minRuns);
    }

    // death rate = deaths in a section / runs that reached it
    int reached = total;
    int worst = -1, late = -1;
    float worstRate = 0.f, lateRate = 0.f;
    for (int i = 0; i < 20; i++) {
        if (reached >= 5) {
            float rate = static_cast<float>(ends[i]) / reached;
            if (rate > worstRate) { worstRate = rate; worst = i; }
            if (i >= setting("choke-percent") / 5 && rate > lateRate) { lateRate = rate; late = i; }
        }
        reached -= ends[i];
    }

    auto out = fmt::format("Runs: {}   Best: {}%\n", total, best);
    if (worst >= 0) {
        out += fmt::format(
            "<cr>Hardest spot:</c> {}-{}% (you die there {:.0f}% of the times you reach it). Fixing this will help your runs the most.\n",
            worst * 5, worst * 5 + 5, worstRate * 100
        );
        auto& voice = voiceOf(currentCoach());
        out += fmt::format(
            "<cg>{}</c> {} {}\n",
            voice.drill, spot(std::max(0, worst * 5 - 5), worst * 5 + 5), voice.cheer
        );
    }
    if (late >= 0) {
        out += fmt::format(
            "<cy>Choke zone:</c> {}-{}% ({:.0f}% death rate). You know this part, so stay relaxed and do runs from 50% to the end.",
            late * 5, late * 5 + 5, lateRate * 100
        );
    }
    return out;
}

static std::string modeOf(PlayerObject* p) {
    std::string mode = "cube";
    if (p->m_isShip) mode = "ship";
    else if (p->m_isBird) mode = "ufo";
    else if (p->m_isBall) mode = "ball";
    else if (p->m_isDart) mode = "wave";
    else if (p->m_isRobot) mode = "robot";
    else if (p->m_isSpider) mode = "spider";
    else if (p->m_isSwing) mode = "swing";
    if (p->m_vehicleSize < 1.f) mode = "mini " + mode;
    return mode;
}

static std::vector<std::string> loadModes(GJGameLevel* level) {
    auto modes = Mod::get()->getSavedValue<std::vector<std::string>>("modes-" + levelKey(level));
    modes.resize(20);
    return modes;
}

static std::string howTo(std::string const& mode) {
    std::string tip = "Watch the spot in practice mode and click to the music. Slow it down in your head and learn one click at a time.";
    if (mode.ends_with("cube")) tip = "Learn where each click goes. Hold only when the jumps repeat. Watch for orbs and pads that change your timing.";
    if (mode.ends_with("ship")) tip = "Use short, even taps to stay level. Look ahead, not at your icon. Ease off before tight gaps so you don't overcorrect.";
    if (mode.ends_with("ufo")) tip = "Each click is one hop. Find a steady rhythm and click a bit early. Don't spam, since each extra click throws off your height.";
    if (mode.ends_with("ball")) tip = "Click once per gravity switch. Count the clicks out loud. Click just before you touch the surface.";
    if (mode.ends_with("wave")) tip = "Make small, quick clicks and aim for the middle of the gap. Keep your eyes slightly ahead and breathe normally.";
    if (mode.ends_with("robot")) tip = "Hold length sets jump height. Practice short and long holds. Notice which jumps need a full hold and which need a tap.";
    if (mode.ends_with("spider")) tip = "The teleport is instant, so memorize the order of clicks. Say the pattern to yourself until it feels automatic.";
    if (mode.ends_with("swing")) tip = "Click to flip early, because it takes a moment to turn around. Small, steady clicks keep your path smooth.";
    if (mode.starts_with("mini")) tip += " You're mini here, so use lighter taps.";
    return tip;
}

// "map-" holds what you were at every percent, like "mini wave+dual+flipped"
static std::vector<std::string> loadMap(std::string const& key) {
    auto map = Mod::get()->getSavedValue<std::vector<std::string>>("map-" + key);
    map.resize(100);
    return map;
}

static std::string modeName(std::string const& entry) {
    return entry.substr(0, entry.find('+'));
}

// advice for one exact percent, using only what was recorded on this level
static std::string percentAdvice(std::string const& key, int pct) {
    pct = std::clamp(pct, 0, 99);
    int died = 0, reached = 0;
    for (auto& s : Mod::get()->getSavedValue<Sessions>(key)) {
        for (int p : s) {
            if (p >= pct) reached++;
            if (p == pct) died++;
        }
    }
    auto map = loadMap(key);
    auto& here = map[pct];
    std::string out = fmt::format("<cr>{}%</c>", pct);
    if (here.empty()) {
        return out + ": I haven't seen this part yet. Play through it (practice mode counts) and ask again.";
    }
    auto mode = modeName(here);
    out += " (" + mode;
    if (here.find("+dual") != std::string::npos) out += ", dual";
    if (here.find("+flipped") != std::string::npos) out += ", upside down";
    out += ")\n";
    if (died > 0 && reached > 0) {
        out += fmt::format("Died here {} times ({}% of runs that got here).\n", died, died * 100 / reached);
    }
    // a mode change just before this spot
    for (int i = std::max(1, pct - 4); i <= pct; i++) {
        if (!map[i].empty() && !map[i - 1].empty() && modeName(map[i]) != modeName(map[i - 1])) {
            out += fmt::format("At {}% it changes from {} to {}, so plan your first click.\n", i, modeName(map[i - 1]), modeName(map[i]));
        }
    }
    out += howTo(mode) + "\n";
    if (here.find("+dual") != std::string::npos) out += "Both icons react to one click, so watch the harder side.\n";

    // where you clicked on your furthest run
    std::string clicks;
    int shown = 0, count = 0;
    for (int c : Mod::get()->getSavedValue<std::vector<int>>("clk-" + key)) {
        if (c < pct - 3 || c > pct + 2) continue;
        count++;
        if (shown < 8) clicks += fmt::format("{}{}%", shown++ ? ", " : "", c);
    }
    if (count > 0 && Mod::get()->getSavedValue<int>("clk-end-" + key) > pct) {
        out += fmt::format("Your furthest run clicked {} times from {}% to {}%, at: {}.\n", count, std::max(0, pct - 3), pct + 2, clicks);
    }
    out += fmt::format("<cg>Drill:</c> start pos at {}%, get past {}% five times.", std::max(0, pct - 6), std::min(100, pct + 4));
    return out;
}

// One page for each of your three deadliest percents, then general advice
static std::vector<std::string> walkthrough(GJGameLevel* level) {
    int deaths[100] = {};
    for (auto& s : load(level)) {
        for (int p : s) if (p >= 0 && p < 100) deaths[p]++;
    }
    std::vector<std::string> pages;
    for (int n = 0; n < 3; n++) {
        int top = static_cast<int>(std::max_element(deaths, deaths + 100) - deaths);
        if (deaths[top] == 0) break;
        pages.push_back(percentAdvice(levelKey(level), top));
        for (int i = std::max(0, top - 3); i <= std::min(99, top + 3); i++) deaths[i] = 0;
    }
    pages.push_back("<cy>Play better:</c>\nLearn one part at a time.\nLink parts together before full runs.\nTake a short break when you start choking.");
    return pages;
}

static void coachNotify(std::string const& message, float time = 2.f) {
    if (auto icon = portrait(currentCoach())) {
        icon->setScale(20.f / std::max(icon->getContentWidth(), icon->getContentHeight()));
        Notification::create(message, icon, time)->show();
    } else {
        Notification::create(message, NotificationIcon::Info, time)->show();
    }
}

// local calendar day as a number, so streaks can compare days
static int today() {
    auto now = std::time(nullptr);
    std::tm t = *std::localtime(&now);
    t.tm_hour = 12;
    t.tm_min = 0;
    t.tm_sec = 0;
    return static_cast<int>(std::mktime(&t) / 86400);
}

// daily = {day, target %, passes so far}
static std::vector<int> loadDaily() {
    auto d = Mod::get()->getSavedValue<std::vector<int>>("daily");
    d.resize(3);
    if (d[0] != today()) d = {0, 0, 0};
    return d;
}

static void updateDaily(GJGameLevel* level, int percent) {
    auto d = loadDaily();
    if (d[0] == 0) {
        // today's goal comes from the first level with enough runs
        std::vector<int> runs;
        for (auto& s : load(level)) runs.insert(runs.end(), s.begin(), s.end());
        if (runs.size() < 10) return;
        std::sort(runs.begin(), runs.end());
        d = {today(), std::min(runs[runs.size() / 2] + 5, 100), 0};
        Mod::get()->setSavedValue<std::string>("daily-key", levelKey(level));
        Mod::get()->setSavedValue<std::string>("daily-name", std::string(level->m_levelName));
        coachNotify(fmt::format("Daily challenge: reach {}% five times!", d[1]), 4.f);
    } else if (Mod::get()->getSavedValue<std::string>("daily-key") == levelKey(level) && percent >= d[1] && d[2] < 5) {
        d[2]++;
        if (d[2] == 5) {
            int last = Mod::get()->getSavedValue<int>("streak-day");
            int streak = last == today() - 1 ? Mod::get()->getSavedValue<int>("streak") + 1 : 1;
            Mod::get()->setSavedValue<int>("streak", streak);
            Mod::get()->setSavedValue<int>("streak-day", today());
            coachNotify(fmt::format("Challenge done! Streak: {}", streak), 4.f);
        }
    }
    Mod::get()->setSavedValue("daily", d);
}

static std::string dailyText() {
    auto d = loadDaily();
    int last = Mod::get()->getSavedValue<int>("streak-day");
    int streak = last >= today() - 1 ? Mod::get()->getSavedValue<int>("streak") : 0;
    if (d[0] == 0) {
        return fmt::format("Play a level with at least 10 runs to get today's challenge.\n\nStreak: {}", streak);
    }
    return fmt::format(
        "Today on {}:\nReach {}% five times.\n\nDone: {}/5\nStreak: {}",
        Mod::get()->getSavedValue<std::string>("daily-name"), d[1], d[2], streak
    );
}

// remember every practiced level for the progress list
static void rememberLevel(GJGameLevel* level) {
    auto key = levelKey(level);
    auto keys = Mod::get()->getSavedValue<std::vector<std::string>>("levels");
    if (std::find(keys.begin(), keys.end(), key) != keys.end()) return;
    keys.push_back(key);
    Mod::get()->setSavedValue("levels", keys);
    Mod::get()->setSavedValue<std::string>("name-" + key, std::string(level->m_levelName));
}

// three levels per page, newest first; numbers cover the last 10 sessions
static std::vector<std::string> levelPages() {
    auto keys = Mod::get()->getSavedValue<std::vector<std::string>>("levels");
    std::vector<std::string> pages;
    std::string page;
    int count = 0;
    for (auto it = keys.rbegin(); it != keys.rend(); ++it) {
        int ends[21] = {};
        int reached = 0, best = 0;
        for (auto& s : Mod::get()->getSavedValue<Sessions>(*it)) {
            for (int p : s) {
                ends[std::clamp(p / 5, 0, 20)]++;
                best = std::max(best, p);
                reached++;
            }
        }
        int worst = -1;
        float worstRate = 0.f;
        for (int i = 0; i < 20; i++) {
            if (reached >= 5 && static_cast<float>(ends[i]) / reached > worstRate) {
                worstRate = static_cast<float>(ends[i]) / reached;
                worst = i;
            }
            reached -= ends[i];
        }
        auto hard = worst < 0 ? std::string("not enough runs") : fmt::format("{}-{}%", worst * 5, worst * 5 + 5);
        page += fmt::format(
            "<cy>{}</c>\nBest {}%  Hardest {}\n\n",
            Mod::get()->getSavedValue<std::string>("name-" + *it), best, hard
        );
        if (++count % 3 == 0) {
            pages.push_back(page);
            page.clear();
        }
    }
    if (!page.empty()) pages.push_back(page);
    if (pages.empty()) pages.push_back("No levels yet. Play some runs first.");
    return pages;
}

// start pos runs are kept apart from runs from 0%: each is {start, end}
static std::vector<std::vector<int>> loadStartRuns(std::string const& key) {
    return Mod::get()->getSavedValue<std::vector<std::vector<int>>>("sp-" + key);
}

// one page for each of the three most played start positions
static std::vector<std::string> startPosPages(std::string const& key) {
    std::map<int, std::vector<int>> starts;
    for (auto& r : loadStartRuns(key)) {
        if (r.size() == 2) starts[r[0]].push_back(r[1]);
    }
    std::vector<std::pair<size_t, int>> order;
    for (auto& [start, ends] : starts) order.push_back({ends.size(), start});
    std::sort(order.rbegin(), order.rend());
    if (order.size() > 3) order.resize(3);

    auto modes = Mod::get()->getSavedValue<std::vector<std::string>>("modes-" + key);
    modes.resize(20);
    std::vector<std::string> pages;
    for (auto& [tries, start] : order) {
        auto& ends = starts[start];
        int furthest = *std::max_element(ends.begin(), ends.end());
        int sections[21] = {};
        for (int e : ends) sections[std::clamp(e / 5, 0, 20)]++;
        int worst = 0;
        for (int i = 1; i < 20; i++) if (sections[i] > sections[worst]) worst = i;

        auto page = fmt::format("Start pos at {}%: {} runs, furthest {}%.\n\n", start, tries, furthest);
        if (tries < 5) {
            page += "Do at least 5 runs from here so I can spot the problem.";
        } else if (sections[20] * 2 >= static_cast<int>(tries)) {
            page += "You beat it from here at least half the time. Move your start pos earlier and link it.";
        } else if (sections[worst] == 0) {
            page += "You get to the end sometimes. Aim to do it 3 times in a row.";
        } else {
            int exact[101] = {};
            for (int e : ends) if (e < 100) exact[std::clamp(e, 0, 99)]++;
            page += percentAdvice(key, static_cast<int>(std::max_element(exact, exact + 100) - exact));
        }
        pages.push_back(page);
    }
    return pages;
}

static int average(std::vector<int> const& v, size_t from, size_t to) {
    if (to <= from) return 0;
    int sum = 0;
    for (size_t i = from; i < to; i++) sum += v[i];
    return sum / static_cast<int>(to - from);
}

// compares the newer half of the runs with the older half
static std::string trendText(std::vector<int> const& v) {
    if (v.size() < 10) return "Not enough runs for a trend yet.";
    int before = average(v, 0, v.size() / 2), now = average(v, v.size() / 2, v.size());
    if (now >= before + 3) return fmt::format("<cg>Improving:</c> average went from {}% to {}%.", before, now);
    if (now <= before - 3) return fmt::format("<cr>Slipping:</c> average went from {}% to {}%. Rest or go back to practice.", before, now);
    return fmt::format("<cy>Steady:</c> average is about {}%.", now);
}

static std::vector<int> allRuns(std::string const& key) {
    std::vector<int> runs;
    for (auto& s : Mod::get()->getSavedValue<std::vector<std::vector<int>>>(key)) {
        runs.insert(runs.end(), s.begin(), s.end());
    }
    return runs;
}

static std::string zeroSummary(std::string const& key) {
    auto runs = allRuns(key);
    if (runs.empty()) return "<cy>From 0%</c>\nNo runs from 0% yet.";
    auto sorted = runs;
    std::sort(sorted.begin(), sorted.end());
    int early = 0, deep = 0;
    for (int p : runs) {
        if (p < 20) early++;
        if (p >= 60) deep++;
    }
    int n = static_cast<int>(runs.size());
    return fmt::format(
        "<cy>From 0% overview</c>\nRuns: {}   Best: {}%\nAverage: {}%   Median: {}%\nDied before 20%: {}%\nReached 60%: {}%\n{}",
        n, sorted.back(), average(runs, 0, runs.size()), sorted[n / 2], early * 100 / n, deep * 100 / n, trendText(runs)
    );
}

static std::string startSummary(std::string const& key) {
    std::map<int, std::vector<int>> starts;
    for (auto& r : loadStartRuns(key)) {
        if (r.size() == 2) starts[r[0]].push_back(r[1]);
    }
    if (starts.empty()) return "<cy>Start pos</c>\nNo start pos runs yet. Play some and check back.";
    std::string out = "<cy>Start pos overview</c>\n";
    int weakStart = -1, weakGain = 1000, shown = 0;
    for (auto& [start, ends] : starts) {
        int clears = 0;
        for (int e : ends) if (e >= 100) clears++;
        int tries = static_cast<int>(ends.size());
        int gain = std::max(0, average(ends, 0, ends.size()) - start);
        if (tries >= 5 && clears * 2 < tries && gain < weakGain) { weakGain = gain; weakStart = start; }
        if (shown++ < 5) out += fmt::format("From {}%: {} runs, +{}% on average, {}% clear rate\n", start, tries, gain, clears * 100 / tries);
    }
    if (weakStart >= 0) out += fmt::format("<cr>Weakest:</c> from {}%. Practice that one first.", weakStart);
    return out;
}

// answers that use the player's own runs; empty if the question isn't about them
static std::string dataReply(std::string const& q) {
    auto has = [&](char const* word) { return q.find(word) != std::string::npos; };
    bool startPos = has("startpos") || has("start pos");
    bool stats = has(" stats") || has("what should i") || has(" my best") || has("how am i");
    // a percent like "i keep dying at 47"
    int percent = -1;
    for (size_t i = 0; i < q.size(); i++) {
        if (!std::isdigit(static_cast<unsigned char>(q[i]))) continue;
        int v = 0;
        while (i < q.size() && std::isdigit(static_cast<unsigned char>(q[i]))) v = std::min(1000, v * 10 + (q[i++] - '0'));
        if (v > 0 && v < 100) percent = v;
    }
    bool dying = has(" die") || has(" dying") || has(" stuck") || has(" choke") || has(" choking");
    bool trend = has("improving") || has("getting better") || has("getting worse") || has("progress");
    if (has(" daily") || has("challenge")) return dailyText();

    if (dying || trend) {
        auto last = Mod::get()->getSavedValue<std::string>("last-level");
        if (!last.empty()) {
            if (trend) return trendText(allRuns(last));
            if (percent > 0) return percentAdvice(last, percent);
            stats = true;
        }
    }
    if (!startPos && !stats) return "";

    auto key = Mod::get()->getSavedValue<std::string>("last-level");
    if (key.empty()) return "Play a level first, then ask me again.";
    auto name = Mod::get()->getSavedValue<std::string>("name-" + key);

    if (startPos) {
        auto pages = startPosPages(key);
        if (pages.empty()) return "No start pos runs on " + name + " yet. Play a few and ask again.";
        return name + ": " + pages.front();
    }

    int ends[21] = {};
    int reached = 0, best = 0;
    for (auto& s : Mod::get()->getSavedValue<Sessions>(key)) {
        for (int p : s) {
            ends[std::clamp(p / 5, 0, 20)]++;
            best = std::max(best, p);
            reached++;
        }
    }
    int total = reached, worst = -1;
    float worstRate = 0.f;
    for (int i = 0; i < 20; i++) {
        if (reached >= 5 && static_cast<float>(ends[i]) / reached > worstRate) {
            worstRate = static_cast<float>(ends[i]) / reached;
            worst = i;
        }
        reached -= ends[i];
    }
    if (worst < 0) return fmt::format("{}: {} runs, best {}%. Do a few more so I can find your weak spot.", name, total, best);
    return fmt::format(
        "{}: {} runs, best {}%. Work on {}-{}% next. Put a start pos at {}% and pass it 5 times.",
        name, total, best, worst * 5, worst * 5 + 5, std::max(0, worst * 5 - 5)
    );
}

// picks a line, never the same one twice in a row
static std::string newBestText(Coach const& coach, int percent) {
    static std::mt19937 rng(std::random_device{}());
    static size_t last = 0;
    std::string name = coach.name;
    std::vector<char const*> lines = {
        "New best!", "You went further than ever!", "Record broken!",
        "That's new ground!", "Personal record!", "Your furthest yet!"
    };
    bool own = false;
    if (name == "Conix") {
        own = true;
        lines = {"NEW BEST?! NO WAY!", "BRO YOU'RE COOKING!", "WAIT WAIT WAIT. HUGE!", "THE CHOKE IS CANCELLED!", "I'M YELLING. NEW BEST!"};
    } else if (name == "Denni") {
        own = true;
        lines = {"New best. You found the rhythm.", "Smooth. That's further than ever.", "The song carried you. New best.", "Clean flow, new record.", "That run sounded right."};
    }
    size_t pick = rng() % lines.size();
    if (pick == last % lines.size()) pick = (pick + 1) % lines.size();
    last = pick;
    if (own) return fmt::format("{}: {} {}%", name, lines[pick], percent);
    return fmt::format("{} {}%", lines[pick], percent);
}

class $modify(CoachPlayLayer, PlayLayer) {
    struct Fields {
        Sessions sessions;
        bool started = false;
        int startPercent = 0;
        int runsThisVisit = 0;
    };

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->startPercent = this->getCurrentPercentInt();
    }

    bool startPosRun() {
        return !m_isPracticeMode && m_isTestMode && !m_level->isPlatformer() && m_fields->startPercent > 0;
    }

    void recordStartRun(int end) {
        rememberLevel(m_level);
        auto key = levelKey(m_level);
        Mod::get()->setSavedValue<std::string>("last-level", key);
        auto runs = loadStartRuns(key);
        runs.push_back({m_fields->startPercent, end});
        if (runs.size() > 200) runs.erase(runs.begin());
        Mod::get()->setSavedValue("sp-" + key, runs);
    }

    // Only real runs: no practice, no start pos / testmode, no platformer
    bool tracking() {
        return !m_isPracticeMode && !m_isTestMode && !m_level->isPlatformer();
    }

    void record(int percent) {
        rememberLevel(m_level);
        Mod::get()->setSavedValue<std::string>("last-level", levelKey(m_level));
        if (++m_fields->runsThisVisit % 100 == 0) {
            coachNotify(fmt::format("{} runs this visit. Stretch your hands!", m_fields->runsThisVisit), 4.f);
        }
        auto f = m_fields.self();
        if (!f->started) {
            f->sessions = load(m_level);
            f->sessions.push_back({});
            // keep the 10 most recent sessions
            if (f->sessions.size() > 10) f->sessions.erase(f->sessions.begin());
            f->started = true;
        }
        f->sessions.back().push_back(percent);
        Mod::get()->setSavedValue(levelKey(m_level), f->sessions);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool wasDead = player->m_isDead;
        auto mode = modeOf(player);
        // the game's saved best, read before this death updates it
        int oldBest = m_level->m_normalPercent.value();
        PlayLayer::destroyPlayer(player, object);
        if (!wasDead && player->m_isDead && startPosRun()) {
            int end = std::min(this->getCurrentPercentInt(), 99);
            recordStartRun(end);
            auto modes = loadModes(m_level);
            modes[std::clamp(end / 5, 0, 19)] = modeOf(player);
            Mod::get()->setSavedValue("modes-" + levelKey(m_level), modes);
        }
        if (!wasDead && player->m_isDead && tracking()) {
            int percent = std::min(this->getCurrentPercentInt(), 99);
            record(percent);
            if (percent > oldBest && oldBest > 0) {
                auto& coach = currentCoach();
                auto message = newBestText(coach, percent);
                // remember it so the chat menu can show it too
                Mod::get()->setSavedValue<std::string>(
                    "last-best", fmt::format("{} (on {})", message, std::string(m_level->m_levelName))
                );
                if (auto icon = portrait(coach)) {
                    icon->setScale(20.f / std::max(icon->getContentWidth(), icon->getContentHeight()));
                    Notification::create(message, icon)->show();
                } else {
                    Notification::create(message, NotificationIcon::Success)->show();
                }
            } else if (Mod::get()->getSettingValue<bool>("run-ratings")) {
                // only notable runs, so it doesn't pop up every death
                if (percent >= setting("choke-percent")) {
                    coachNotify(fmt::format("Choke at {}%. So close!", percent));
                } else if (percent >= 20 && percent >= oldBest * 3 / 4) {
                    coachNotify(fmt::format("Great run: {}%", percent));
                }
            }
            auto modes = loadModes(m_level);
            modes[std::clamp(percent / 5, 0, 19)] = mode;
            Mod::get()->setSavedValue("modes-" + levelKey(m_level), modes);
            updateDaily(m_level, percent);
        }
    }

    void levelComplete() {
        if (startPosRun()) recordStartRun(100);
        if (tracking()) {
            record(100);
            updateDaily(m_level, 100);
        }
        PlayLayer::levelComplete();
    }

    // session review when leaving a level
    void onQuit() {
        auto f = m_fields.self();
        if (f->started && !f->sessions.back().empty()) {
            auto& now = f->sessions.back();
            int best = *std::max_element(now.begin(), now.end());
            auto text = fmt::format("{} runs, best {}%.", now.size(), best);
            if (f->sessions.size() > 1 && !f->sessions[f->sessions.size() - 2].empty()) {
                auto& before = f->sessions[f->sessions.size() - 2];
                int old = *std::max_element(before.begin(), before.end());
                if (best > old) text += fmt::format(" Up from {}% last time!", old);
                else if (best == old) text += " Same as last time.";
                else text += fmt::format(" Last time you hit {}%.", old);
            }
            Mod::get()->setSavedValue<std::string>(
                "last-session", fmt::format("Last session on {}: {}", std::string(m_level->m_levelName), text)
            );
            if (Mod::get()->getSettingValue<bool>("session-review")) coachNotify(text, 5.f);
        }
        PlayLayer::onQuit();
    }
};

static ButtonSprite* cleanButton(char const* text, float maxWidth = 90.f) {
    auto sprite = ButtonSprite::create(text);
    sprite->setScale(std::min(.65f, maxWidth / sprite->getContentWidth()));
    return sprite;
}

// Button art for the selected coach, or a text button if they don't have any yet
static CCNode* buttonArt(char const* kind, char const* label) {
    auto box = CCNode::create();
    float size = static_cast<float>(setting("button-size"));
    box->setContentSize({size, size});
    auto file = fmt::format("{}/{}-{}.png", Mod::get()->getID(), currentCoach().id, kind);
    CCSprite* art = CCSprite::create(file.c_str());
    // missing files can come back as a fallback sprite, so check the real path too
    bool found = art && CCFileUtils::get()->isFileExist(
        CCFileUtils::get()->fullPathForFilename(file.c_str(), false)
    );
    CCNode* node = art;
    if (found) {
    node->setScale(size / std::max(art->getContentWidth(), art->getContentHeight()));
    } else {
        node = ButtonSprite::create(label);
        node->setScale(std::min(1.0f, size / node->getContentWidth()));
    }
    node->setPosition({size / 2.f, size / 2.f});
    box->addChild(node);
    return box;
}

static void refreshButtons() {
    auto scene = CCDirector::get()->getRunningScene();
    if (auto b = typeinfo_cast<CCMenuItemSpriteExtra*>(scene->getChildByIDRecursive("coach-button"_spr))) {
        b->setNormalImage(buttonArt("review", "Coach"));
    }
    if (auto b = typeinfo_cast<CCMenuItemSpriteExtra*>(scene->getChildByIDRecursive("select-button"_spr))) {
        b->setNormalImage(buttonArt("select", "Coaches"));
    }
}

class CoachPicker : public Popup {
    CCLabelBMFont* m_info = nullptr;
    CCLayerColor* m_marker = nullptr;

    bool init() {
        if (!Popup::init(380.f, 280.f)) return false;
        this->setTitle("Pick your coach");

        auto center = m_mainLayer->getContentSize() / 2;
        // green square behind the selected coach
        m_marker = CCLayerColor::create({80, 220, 120, 255}, 66.f, 66.f);
        m_mainLayer->addChild(m_marker);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);

        for (int i = 0; i < static_cast<int>(std::size(COACHES)); i++) {
            CCNode* img = portrait(COACHES[i]);
            if (!img) img = ButtonSprite::create(COACHES[i].name);
            img->setScale(60.f / std::max(img->getContentWidth(), img->getContentHeight()));
            auto button = CCMenuItemSpriteExtra::create(img, this, menu_selector(CoachPicker::onPick));
            button->setTag(i);
            button->setPosition({center.width + (i % 4 - 1.5f) * 85.f, center.height + 45.f - (i / 4) * 70.f});
            menu->addChild(button);
        }

        m_info = CCLabelBMFont::create("", "chatFont.fnt", 340.f, kCCTextAlignmentCenter);
        m_info->setPosition({center.width, 40.f});
        m_mainLayer->addChild(m_info);
        this->showSelected();
        return true;
    }

    void showSelected() {
        auto& c = currentCoach();
        m_info->setString(fmt::format("{}\n{}", c.name, c.bio).c_str());
        int i = static_cast<int>(&c - COACHES);
        auto center = m_mainLayer->getContentSize() / 2;
        m_marker->setPosition({center.width + (i % 4 - 1.5f) * 85.f - 33.f, center.height + 45.f - (i / 4) * 70.f - 33.f});
    }

    void onPick(CCObject* sender) {
        Mod::get()->setSavedValue<std::string>("coach", COACHES[sender->getTag()].id);
        this->showSelected();
        refreshButtons();
    }

public:
    static CoachPicker* create() {
        auto ret = new CoachPicker();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class CoachWalkthrough : public Popup {
    std::vector<std::string> m_pages;
    size_t m_page = 0;
    CCNode* m_text = nullptr;

    bool init(std::vector<std::string> pages, std::string const& title) {
        if (!Popup::init(420.f, 260.f)) return false;
        m_pages = std::move(pages);
        auto& c = currentCoach();
        auto heading = title.empty() ? fmt::format("{}'s walkthrough", c.name) : title;
        this->setTitle(heading.c_str());
        auto size = m_mainLayer->getContentSize();

        if (auto img = portrait(c)) {
            img->setScale(80.f / std::max(img->getContentWidth(), img->getContentHeight()));
            img->setPosition({55.f, size.height / 2});
            m_mainLayer->addChild(img);
        }

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto next = CCMenuItemSpriteExtra::create(
            cleanButton("Next", 90.f), this, menu_selector(CoachWalkthrough::onNext)
        );
        next->setPosition({size.width / 2, 30.f});
        menu->addChild(next);

        this->showPage();
        return true;
    }

    void showPage() {
        if (m_text) m_text->removeFromParent();
        // scrolls, so long advice can't cover the buttons
        auto text = MDTextArea::create(m_pages[m_page], {270.f, 160.f});
        text->setAnchorPoint({.5f, .5f});
        text->setPosition({270.f, m_mainLayer->getContentSize().height / 2 + 5.f});
        m_text = text;
        m_mainLayer->addChild(m_text);
    }

    void onNext(CCObject*) {
        m_page = (m_page + 1) % m_pages.size();
        this->showPage();
    }

public:
    static CoachWalkthrough* create(std::vector<std::string> pages, std::string const& title = "") {
        auto ret = new CoachWalkthrough();
        if (ret->init(std::move(pages), title)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class CoachStats : public Popup {
    CCNode* m_view = nullptr;
    GJGameLevel* m_lvl = nullptr;
    int m_tab = 0;

    bool init(GJGameLevel* level) {
        if (!Popup::init(420.f, 260.f)) return false;
        m_lvl = level;
        this->setTitle("Your stats");
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto next = CCMenuItemSpriteExtra::create(
            cleanButton("Next", 90.f), this, menu_selector(CoachStats::onNext)
        );
        next->setPosition({210.f, 25.f});
        menu->addChild(next);
        auto reset = CCMenuItemSpriteExtra::create(
            cleanButton("Reset", 90.f), this, menu_selector(CoachStats::onReset)
        );
        reset->setPosition({360.f, 25.f});
        menu->addChild(reset);
        this->draw();
        return true;
    }

    void label(std::string const& text, float x, float y, float scale) {
        auto l = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
        l->setScale(scale);
        l->setPosition({x, y});
        m_view->addChild(l);
    }

    void bar(float x, float width, float value, ccColor4B color) {
        auto b = CCLayerColor::create(color, width, std::max(1.f, value * 110.f));
        b->setPosition({x, 70.f});
        m_view->addChild(b);
    }

    void draw() {
        if (m_view) m_view->removeFromParent();
        m_view = CCNode::create();
        m_mainLayer->addChild(m_view);

        auto sessions = load(m_lvl);
        std::vector<int> runs;
        for (auto& s : sessions) runs.insert(runs.end(), s.begin(), s.end());
        if (runs.empty()) {
            label("No runs yet. Play from 0% first.", 210.f, 130.f, .8f);
            return;
        }

        int ends[21] = {};
        int best = 0, sum = 0;
        for (int p : runs) {
            ends[std::clamp(p / 5, 0, 20)]++;
            best = std::max(best, p);
            sum += p;
        }
        std::sort(runs.begin(), runs.end());
        int total = runs.size();

        // death rate per section, only where 5 or more runs got there
        float rates[20] = {};
        int reached[20] = {};
        int left = total, worst = -1;
        for (int i = 0; i < 20; i++) {
            reached[i] = left;
            if (left >= 5) rates[i] = static_cast<float>(ends[i]) / left;
            if (rates[i] > 0.f && (worst < 0 || rates[i] > rates[worst])) worst = i;
            left -= ends[i];
        }

        if (m_tab == 0) {
            label("Death rate by section (taller = harder)", 210.f, 205.f, .7f);
            for (int i = 0; i < 20; i++) {
                ccColor4B color = i == worst ? ccColor4B{255, 80, 80, 255} : ccColor4B{80, 180, 255, 255};
                bar(52.f + i * 16.f, 12.f, rates[i], color);
            }
            label("100%", 30.f, 180.f, .5f);
            label("0%", 35.f, 70.f, .5f);
            label("0%", 58.f, 60.f, .5f);
            label("50%", 212.f, 60.f, .5f);
            label("100%", 368.f, 60.f, .5f);
            label(fmt::format("Runs {}  Best {}%  Average {}%  Median {}%",
                total, best, sum / total, runs[total / 2]), 210.f, 48.f, .6f);
        }
        else if (m_tab == 1) {
            label("Sessions, oldest to newest (green best, blue average)", 210.f, 205.f, .65f);
            int i = 0;
            for (auto& s : sessions) {
                if (s.empty()) continue;
                int top = 0, add = 0;
                for (int p : s) { top = std::max(top, p); add += p; }
                int avg = add / static_cast<int>(s.size());
                float x = 45.f + i++ * 34.f;
                bar(x, 12.f, top / 100.f, {80, 220, 120, 255});
                bar(x + 13.f, 12.f, avg / 100.f, {80, 180, 255, 255});
                label(fmt::format("{}/{}", top, avg), x + 12.f, 60.f, .45f);
            }
        }
        else {
            std::string plan = "You need more runs before I can find your weak spot.";
            if (worst >= 0) {
                int from = std::max(0, worst * 5 - 5), to = worst * 5 + 5;
                float now = reached[worst] * (1.f - rates[worst]) / total;
                float better = reached[worst] * (1.f - rates[worst] / 2.f) / total;
                plan = fmt::format("1. {}\n2. Link {}% to {}%.\n",
                    spot(from, to), std::max(0, worst * 5 - 20), std::min(100, to + 5));
                if (best < 90) plan += fmt::format("3. Learn {}% to 100% with start pos, ending first.\n", best);
                if (now > 0.f) plan += fmt::format("\nRuns past {}%: 1 in {:.0f}. Halve your deaths there and it is 1 in {:.0f}.",
                    to, 1.f / now, 1.f / better);

                // which game mode kills you most
                auto modes = loadModes(m_lvl);
                std::map<std::string, int> deaths;
                for (int i = 0; i < 20; i++) if (!modes[i].empty()) deaths[modes[i]] += ends[i];
                std::string weak;
                int most = 0;
                for (auto& [mode, n] : deaths) if (n > most) { most = n; weak = mode; }
                if (most > 0) plan += fmt::format("\n\nWeakest mode: {}. {}", weak, howTo(weak));
            }
            label("Fastest way forward", 210.f, 205.f, .8f);
            auto text = MDTextArea::create(plan, {370.f, 140.f});
        text->setAnchorPoint({.5f, .5f});
            text->setPosition({210.f, 120.f});
            m_view->addChild(text);
        }
    }

    void onNext(CCObject*) {
        m_tab = (m_tab + 1) % 3;
        this->draw();
    }

    void onReset(CCObject*) {
        Ref<CoachStats> self = this;
        createQuickPopup(
            "Reset stats", "Delete the coach's saved runs for this level?", "Cancel", "Reset",
            [self](auto, bool yes) {
                if (!yes) return;
                Mod::get()->setSavedValue(levelKey(self->m_lvl), Sessions{});
                Mod::get()->setSavedValue("modes-" + levelKey(self->m_lvl), std::vector<std::string>(20));
                Mod::get()->setSavedValue("timing-" + levelKey(self->m_lvl), std::vector<std::vector<int>>{});
                // forget the current session too, or the old runs get saved back
                if (auto play = PlayLayer::get()) {
                    static_cast<CoachPlayLayer*>(play)->m_fields->started = false;
                }
                self->draw();
            }
        );
    }

public:
    static CoachStats* create(GJGameLevel* level) {
        auto ret = new CoachStats();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class CoachReview : public Popup {
    bool init(std::string const& stats) {
        if (!Popup::init(420.f, 260.f)) return false;
        auto& c = currentCoach();
        this->setTitle(c.name);
        auto size = m_mainLayer->getContentSize();

        if (auto img = portrait(c)) {
            img->setScale(80.f / std::max(img->getContentWidth(), img->getContentHeight()));
            img->setPosition({55.f, size.height / 2});
            m_mainLayer->addChild(img);
        }

        // scrolls if it's too long, so it can't cover the buttons
        auto text = MDTextArea::create(
            Mod::get()->getSettingValue<bool>("show-line") ? stats + "\n\n" + randomLine(c) : stats,
            {290.f, 150.f}
        );
        text->setAnchorPoint({.5f, .5f});
        text->setPosition({260.f, size.height / 2});
        m_mainLayer->addChild(text);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto zero = CCMenuItemSpriteExtra::create(
            cleanButton("From 0%", 90.f), this, menu_selector(CoachReview::onWalk)
        );
        auto startPos = CCMenuItemSpriteExtra::create(
            cleanButton("Start Pos", 90.f), this, menu_selector(CoachReview::onStartPos)
        );
        auto stat = CCMenuItemSpriteExtra::create(
            cleanButton("Stats", 90.f), this, menu_selector(CoachReview::onStats)
        );
        zero->setPosition({110.f, 28.f});
        startPos->setPosition({225.f, 28.f});
        stat->setPosition({330.f, 28.f});
        menu->addChild(zero);
        menu->addChild(startPos);
        menu->addChild(stat);
        return true;
    }

    void onStats(CCObject*) {
        auto play = PlayLayer::get();
        if (play) CoachStats::create(play->m_level)->show();
    }

    void onWalk(CCObject*) {
        auto play = PlayLayer::get();
        if (!play) return;
        auto pages = walkthrough(play->m_level);
        pages.insert(pages.begin(), zeroSummary(levelKey(play->m_level)));
        CoachWalkthrough::create(pages, "From 0% analysis")->show();
    }

    void onStartPos(CCObject*) {
        auto play = PlayLayer::get();
        if (!play) return;
        auto key = levelKey(play->m_level);
        auto pages = startPosPages(key);
        pages.insert(pages.begin(), startSummary(key));
        CoachWalkthrough::create(pages, "Start pos analysis")->show();
    }

public:
    static CoachReview* create(std::string const& stats) {
        auto ret = new CoachReview();
        if (ret->init(stats)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(CoachPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // our own menu, so other mods' layouts can't hide the button
        auto button = CCMenuItemSpriteExtra::create(
            buttonArt("review", "Coach"), this,
            menu_selector(CoachPauseLayer::onCoach)
        );
        button->setID("coach-button"_spr);

        auto menu = CCMenu::create();
        menu->setID("coach-menu"_spr);
        menu->setPosition({CCDirector::get()->getWinSize().width - setting("button-size") / 2.f - 12.f, setting("button-size") / 2.f + 12.f});
        menu->addChild(button);
        this->addChild(menu, 10);

        auto pick = CCMenuItemSpriteExtra::create(
            buttonArt("select", "Coaches"), this,
            menu_selector(CoachPauseLayer::onPicker)
        );
        pick->setID("select-button"_spr);
        pick->setPosition({-setting("button-size") - 6.f, 0.f});
        menu->addChild(pick);
    }

    void onCoach(CCObject*) {
        auto play = PlayLayer::get();
        if (!play) return;
        CoachReview::create(report(play->m_level))->show();
    }

    void onPicker(CCObject*) {
        CoachPicker::create()->show();
    }
};

// Offline replies. Keys are split by | and match the start of a word.
// A space after a key means the whole word. First matching topic wins.
// ===== Extras: graphs, plan, markers, clutch, certificate, achievements, moods, clicks =====
static std::string lastKey() {
    return Mod::get()->getSavedValue<std::string>("last-level");
}

static void unlock(std::string const& name) {
    auto list = Mod::get()->getSavedValue<std::vector<std::string>>("ach");
    if (std::find(list.begin(), list.end(), name) != list.end()) return;
    list.push_back(name);
    Mod::get()->setSavedValue("ach", list);
    coachNotify("Achievement: " + name, 4.f);
}

// most dangerous 5% section, or -1 without enough runs
static int worstSection(std::string const& key) {
    int ends[21] = {};
    int reached = 0;
    for (auto& s : Mod::get()->getSavedValue<Sessions>(key)) {
        for (int p : s) {
            ends[std::clamp(p / 5, 0, 20)]++;
            reached++;
        }
    }
    int worst = -1;
    float rate = 0.f;
    for (int i = 0; i < 20; i++) {
        if (reached >= 5 && static_cast<float>(ends[i]) / reached > rate) {
            rate = static_cast<float>(ends[i]) / reached;
            worst = i;
        }
        reached -= ends[i];
    }
    return worst;
}

static std::string planText(std::string const& key) {
    int w = Mod::get()->getSavedValue<int>("plan-" + key, -1);
    if (w < 0) {
        w = worstSection(key);
        if (w < 0) return "Play a few more runs first, then I'll build your plan.";
        Mod::get()->setSavedValue<int>("plan-" + key, w);
    }
    int lo = w * 5, hi = lo + 5;
    int part = 0, ending = 0, full = 0;
    for (auto& r : loadStartRuns(key)) {
        if (r.size() != 2) continue;
        if (r[0] <= lo && r[1] >= hi) part++;
        if (r[0] <= 55 && r[1] >= 100) ending++;
    }
    for (auto& s : Mod::get()->getSavedValue<Sessions>(key)) {
        for (int p : s) if (p >= hi) full++;
    }
    if (full >= 3) unlock("Beat your choke spot");
    auto tick = [](int n, int goal) {
        return n >= goal ? std::string("<cg>DONE</c>") : fmt::format("{}/{}", n, goal);
    };
    return fmt::format(
        "<cy>Your practice plan</c>\n1. Pass {}-{}% from a start pos: {}\n2. From 55% or earlier to the end: {}\n3. From 0, get past {}%: {}",
        lo, hi, tick(part, 5), tick(ending, 3), hi, tick(full, 3)
    );
}

static std::string achievementText() {
    auto list = Mod::get()->getSavedValue<std::vector<std::string>>("ach");
    std::string out = "<cy>Achievements</c>\nGoals: 100 runs in a day, 7-day streak, beat your choke spot, first clear.\n\n";
    if (list.empty()) return out + "None unlocked yet.";
    for (auto& a : list) out += "<cg>" + a + "</c>\n";
    return out;
}

// mood comes from how the last 10 runs compare with the whole session
static int mood(std::string const& key) {
    auto sessions = Mod::get()->getSavedValue<Sessions>(key);
    if (sessions.empty() || sessions.back().size() < 15) return 0;
    auto& s = sessions.back();
    float all = 0.f, recent = 0.f;
    for (int p : s) all += p;
    for (size_t i = s.size() - 10; i < s.size(); i++) recent += s[i];
    all /= s.size();
    recent /= 10.f;
    if (recent > all * 1.15f) return 1;
    if (recent < all * .75f) return -1;
    return 0;
}

class CoachGraph : public Popup {
    CCNode* m_graph = nullptr;
    bool m_progress = false;

    bool init() {
        if (!Popup::init(420.f, 260.f)) return false;
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto swap = CCMenuItemSpriteExtra::create(
            cleanButton("Switch", 90.f), this, menu_selector(CoachGraph::onSwitch)
        );
        swap->setPosition({210.f, 25.f});
        menu->addChild(swap);
        this->redraw();
        return true;
    }

    void label(std::string const& text, CCPoint pos, float scale) {
        auto node = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        node->setScale(scale);
        node->setPosition(pos);
        m_graph->addChild(node);
    }

    void redraw() {
        if (m_graph) m_graph->removeFromParent();
        m_graph = CCNode::create();
        m_mainLayer->addChild(m_graph);
        this->setTitle(m_progress ? "Progress (green best, blue average)" : "Where you die");
        auto sessions = Mod::get()->getSavedValue<Sessions>(lastKey());
        label("0%", {40.f, 58.f}, .3f);

        if (!m_progress) {
            int ends[20] = {};
            int most = 1;
            for (auto& s : sessions) {
                for (int p : s) if (p < 100) most = std::max(most, ++ends[std::clamp(p / 5, 0, 19)]);
            }
            for (int i = 0; i < 20; i++) {
                auto bar = CCLayerColor::create({255, 90, 90, 255}, 14.f, 140.f * ends[i] / most);
                bar->setPosition({40.f + i * 17.f, 70.f});
                m_graph->addChild(bar);
            }
            label("100%", {375.f, 58.f}, .3f);
            label(fmt::format("Tallest bar: {} deaths", most), {210.f, 220.f}, .35f);
            return;
        }

        auto lines = CCDrawNode::create();
        m_graph->addChild(lines);
        CCPoint lastBest, lastAvg;
        int n = 0;
        for (auto& s : sessions) {
            if (s.empty()) continue;
            int best = *std::max_element(s.begin(), s.end());
            float sum = 0.f;
            for (int p : s) sum += p;
            CCPoint b{50.f + n * 35.f, 70.f + best * 1.4f};
            CCPoint a{50.f + n * 35.f, 70.f + sum / s.size() * 1.4f};
            lines->drawDot(b, 3.f, {0.f, 1.f, 0.f, 1.f});
            lines->drawDot(a, 3.f, {.3f, .6f, 1.f, 1.f});
            if (n > 0) {
                lines->drawSegment(lastBest, b, 1.f, {0.f, 1.f, 0.f, 1.f});
                lines->drawSegment(lastAvg, a, 1.f, {.3f, .6f, 1.f, 1.f});
            }
            lastBest = b;
            lastAvg = a;
            n++;
        }
        label("Last 10 sessions", {210.f, 55.f}, .3f);
    }

    void onSwitch(CCObject*) {
        m_progress = !m_progress;
        this->redraw();
    }

public:
    static CoachGraph* create() {
        auto ret = new CoachGraph();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(ExtraPlayLayer, PlayLayer) {
    struct Fields {
        std::vector<float> clicks;
        std::vector<float> bestClicks;
        std::vector<int> clickPct;
        int furthest = 0;
    };

    // ghost markers: red = hardest spot, green = your best
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        auto bar = this->getChildByIDRecursive("progress-bar");
        if (!bar || m_level->isPlatformer()) return;
        auto mark = [bar](int percent, ccColor4B color) {
            auto size = bar->getContentSize();
            auto line = CCLayerColor::create(color, 2.f, size.height + 6.f);
            line->setPosition({size.width * percent / 100.f - 1.f, -3.f});
            bar->addChild(line, 10);
        };
        int worst = worstSection(levelKey(m_level));
        if (worst >= 0) mark(worst * 5, {255, 60, 60, 255});
        int best = m_level->m_normalPercent.value();
        if (best > 0 && best < 100) mark(best, {60, 255, 60, 255});
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->clicks.clear();
        m_fields->clickPct.clear();
    }

    void saveClicks(int end) {
        if (m_isPracticeMode || m_level->isPlatformer()) return;
        auto key = levelKey(m_level);
        if (end < Mod::get()->getSavedValue<int>("clk-end-" + key)) return;
        Mod::get()->setSavedValue<int>("clk-end-" + key, end);
        Mod::get()->setSavedValue("clk-" + key, m_fields->clickPct);
    }

    void countRun() {
        auto d = Mod::get()->getSavedValue<std::vector<int>>("count");
        d.resize(2);
        if (d[0] != today()) d = {today(), 0};
        d[1]++;
        Mod::get()->setSavedValue("count", d);
        if (d[1] >= 100) unlock("100 runs in a day");
        if (Mod::get()->getSavedValue<int>("streak") >= 7) unlock("7-day streak");
        auto first = "first-" + levelKey(m_level);
        if (Mod::get()->getSavedValue<int>(first) == 0) Mod::get()->setSavedValue<int>(first, today());
    }

    // compare the last click with the closest click from your furthest run this visit
    void checkClicks(int percent) {
        auto f = m_fields.self();
        if (percent > f->furthest) {
            f->furthest = percent;
            f->bestClicks = f->clicks;
            return;
        }
        if (f->clicks.empty() || f->bestClicks.empty()) return;
        float mine = f->clicks.back();
        float close = f->bestClicks.front();
        for (float x : f->bestClicks) if (std::abs(x - mine) < std::abs(close - mine)) close = x;
        float diff = mine - close;
        if (percent < 20 || std::abs(diff) < 6.f || std::abs(diff) > 75.f) return;
        if (!Mod::get()->getSettingValue<bool>("run-ratings")) return;
        coachNotify(diff < 0 ? "Last click looked early." : "Last click looked late.");
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool wasDead = player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        if (!wasDead && player->m_isDead) saveClicks(this->getCurrentPercentInt());
        if (wasDead || !player->m_isDead || m_isPracticeMode || m_isTestMode || m_level->isPlatformer()) return;
        int percent = std::min(this->getCurrentPercentInt(), 99);
        countRun();
        checkClicks(percent);
    }

    void levelComplete() {
        saveClicks(100);
        if (!m_isPracticeMode && !m_isTestMode && !m_level->isPlatformer()) {
            countRun();
            unlock("First clear");
            auto key = levelKey(m_level);
            int choke = 0;
            for (auto& s : Mod::get()->getSavedValue<Sessions>(key)) {
                for (int p : s) if (p < 100) choke = std::max(choke, p);
            }
            int days = today() - Mod::get()->getSavedValue<int>("first-" + key) + 1;
            auto cert = fmt::format(
                "<cy>Certificate</c>\n{} beaten!\nAttempts: {}\nWorst choke: {}%\nDays since tracking began: {}",
                std::string(m_level->m_levelName), m_level->m_attempts.value(), choke, days
            );
            Mod::get()->setSavedValue<std::string>("last-cert", cert);
            coachNotify("Certificate earned! See Menu in the chat.", 5.f);
        }
        PlayLayer::levelComplete();
    }
};

class $modify(ClickGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        auto play = PlayLayer::get();
        if (!down || !isPlayer1 || button != 1 || !play || !play->m_player1) return;
        if (static_cast<GJBaseGameLayer*>(play) != this) return;
        static_cast<ExtraPlayLayer*>(play)->m_fields->clicks.push_back(play->m_player1->getPositionX());
        static_cast<ExtraPlayLayer*>(play)->m_fields->clickPct.push_back(play->getCurrentPercentInt());
    }
};

class $modify(MapPlayLayer, PlayLayer) {
    struct Fields {
        std::vector<std::string> map;
        bool changed = false;
    };

    // note what you are at each percent, in any mode including practice
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto player = m_player1;
        if (!player || player->m_isDead || !m_level || m_level->isPlatformer()) return;
        int pct = this->getCurrentPercentInt();
        if (pct < 0 || pct > 99) return;
        auto f = m_fields.self();
        if (f->map.empty()) f->map = loadMap(levelKey(m_level));
        auto entry = modeOf(player);
        if (m_gameState.m_isDualMode) entry += "+dual";
        if (player->m_isUpsideDown) entry += "+flipped";
        if (f->map[pct] == entry) return;
        f->map[pct] = entry;
        f->changed = true;
    }

    void saveMap() {
        auto f = m_fields.self();
        if (!f->changed) return;
        Mod::get()->setSavedValue("map-" + levelKey(m_level), f->map);
        f->changed = false;
    }

    void resetLevel() {
        this->saveMap();
        PlayLayer::resetLevel();
    }

    void levelComplete() {
        this->saveMap();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        this->saveMap();
        PlayLayer::onQuit();
    }
};

// ===== Training: live section practice and sightread practice =====
static int trainMode = 0;      // 0 off, 1 live practice, 2 sightread
static int trainTarget = 50;   // percent being drilled
static int trainPasses = 0;
static int sightTries = 0;
static int sightBest = 0;

static int deadliest(std::string const& key) {
    int deaths[100] = {};
    for (auto& s : Mod::get()->getSavedValue<Sessions>(key)) {
        for (int p : s) if (p >= 0 && p < 100) deaths[p]++;
    }
    int top = static_cast<int>(std::max_element(deaths, deaths + 100) - deaths);
    return deaths[top] > 0 ? top : 50;
}

class $modify(TrainPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* label = nullptr;
        int startAt = 0;
        bool passed = false;
    };

    void say(std::string const& text) {
        auto f = m_fields.self();
        if (!f->label) {
            auto win = CCDirector::get()->getWinSize();
            f->label = CCLabelBMFont::create("", "bigFont.fnt");
            f->label->setPosition({win.width / 2, win.height - 40.f});
            f->label->setOpacity(190);
            this->addChild(f->label, 1000);
        }
        f->label->setString(text.c_str());
        f->label->limitLabelWidth(300.f, .45f, .2f);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->startAt = this->getCurrentPercentInt();
        m_fields->passed = false;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (trainMode == 0 || !m_player1 || !m_level || m_level->isPlatformer()) {
            if (f->label) f->label->setString("");
            return;
        }
        if (m_player1->m_isDead) return;
        int pct = this->getCurrentPercentInt();

        if (trainMode == 2) {
            this->say(fmt::format("Sightread try {}/3 - eyes ahead", std::min(sightTries + 1, 3)));
            return;
        }

        if (!f->passed && f->startAt < trainTarget && pct >= std::min(99, trainTarget + 4)) {
            f->passed = true;
            trainPasses++;
            if (trainPasses == 5) coachNotify(fmt::format("{}% drilled! Now link it from earlier.", trainTarget), 4.f);
        }

        auto map = loadMapCache();
        if (pct < trainTarget && pct >= trainTarget - 6) {
            auto mode = modeName(map[std::clamp(trainTarget, 0, 99)]);
            this->say(fmt::format("GET READY: {} at {}%", mode.empty() ? "hard part" : mode, trainTarget));
            return;
        }
        // warn about the next mode change
        for (int i = pct + 1; i <= std::min(99, pct + 4); i++) {
            if (!map[i].empty() && !map[i - 1].empty() && modeName(map[i]) != modeName(map[i - 1])) {
                this->say(fmt::format("Next: {} at {}%", modeName(map[i]), i));
                return;
            }
        }
        this->say(fmt::format("Drilling {}%  -  passes {}/5", trainTarget, trainPasses));
    }

    // reading saved data every frame is slow, so keep a copy
    std::vector<std::string> const& loadMapCache() {
        static std::vector<std::string> map;
        static std::string key;
        static int age = 0;
        auto now = levelKey(m_level);
        if (now != key || ++age > 240) {
            key = now;
            map = loadMap(now);
            age = 0;
        }
        return map;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool wasDead = player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        if (wasDead || !player->m_isDead || trainMode == 0) return;
        int pct = std::min(this->getCurrentPercentInt(), 99);
        if (trainMode == 1) {
            if (std::abs(pct - trainTarget) <= 4) {
                auto mode = modeName(loadMapCache()[pct]);
                coachNotify(fmt::format("Died at {}%. {}", pct, mode.empty() ? std::string("Watch your timing.") : howTo(mode)), 3.f);
            }
            return;
        }
        this->sightResult(pct);
    }

    void levelComplete() {
        if (trainMode == 2) this->sightResult(100);
        PlayLayer::levelComplete();
    }

    void sightResult(int pct) {
        // only full runs count for sightreading
        if (m_fields->startAt > 0) return;
        sightBest = std::max(sightBest, pct);
        if (++sightTries < 3 && pct < 100) return;
        auto scores = Mod::get()->getSavedValue<std::vector<int>>("sight");
        int sum = 0;
        for (int s : scores) sum += s;
        auto text = fmt::format("Sightread score: {}%.", sightBest);
        if (!scores.empty()) text += fmt::format(" Your average is {}%.", sum / static_cast<int>(scores.size()));
        scores.push_back(sightBest);
        if (scores.size() > 20) scores.erase(scores.begin());
        Mod::get()->setSavedValue("sight", scores);
        coachNotify(text, 5.f);
        trainMode = 0;
    }

    void onQuit() {
        trainMode = 0;
        PlayLayer::onQuit();
    }
};

class CoachTrain : public Popup {
    CCLabelBMFont* m_info = nullptr;

    bool init() {
        if (!Popup::init(360.f, 230.f)) return false;
        this->setTitle("Training");
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto add = [&](char const* text, float x, float y, SEL_MenuHandler handler, int tag) {
            auto button = CCMenuItemSpriteExtra::create(cleanButton(text, 130.f), this, handler);
            button->setPosition({x, y});
            button->setTag(tag);
            menu->addChild(button);
        };
        add("-5", 60.f, 135.f, menu_selector(CoachTrain::onStep), -5);
        add("-1", 110.f, 135.f, menu_selector(CoachTrain::onStep), -1);
        add("+1", 250.f, 135.f, menu_selector(CoachTrain::onStep), 1);
        add("+5", 300.f, 135.f, menu_selector(CoachTrain::onStep), 5);
        add("Live practice", 100.f, 80.f, menu_selector(CoachTrain::onMode), 1);
        add("Sightread", 260.f, 80.f, menu_selector(CoachTrain::onMode), 2);
        add("Stop", 180.f, 35.f, menu_selector(CoachTrain::onMode), 0);

        m_info = CCLabelBMFont::create("", "bigFont.fnt");
        m_info->setPosition({180.f, 170.f});
        m_mainLayer->addChild(m_info);
        this->refresh();
        return true;
    }

    void refresh() {
        static char const* NAMES[] = {"Off", "Live practice", "Sightread"};
        m_info->setString(fmt::format("Target {}%  -  {}", trainTarget, NAMES[trainMode]).c_str());
        m_info->limitLabelWidth(320.f, .5f, .2f);
    }

    void onStep(CCObject* sender) {
        trainTarget = std::clamp(trainTarget + sender->getTag(), 1, 99);
        trainPasses = 0;
        this->refresh();
    }

    void onMode(CCObject* sender) {
        trainMode = sender->getTag();
        trainPasses = 0;
        sightTries = 0;
        sightBest = 0;
        this->refresh();
        if (trainMode == 2) {
            FLAlertLayer::create("Sightread", "Use a level you've never played. Restart from 0%: you get 3 tries with no hints.", "OK")->show();
        }
    }

public:
    static CoachTrain* create() {
        auto ret = new CoachTrain();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(TrainPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto button = CCMenuItemSpriteExtra::create(
            cleanButton("Train", setting("button-size")), this, menu_selector(TrainPauseLayer::onTrain)
        );
        float size = setting("button-size");
        auto menu = CCMenu::create();
        menu->setID("train-menu"_spr);
        menu->setPosition({CCDirector::get()->getWinSize().width - size / 2.f - 12.f, size * 1.5f + 22.f});
        menu->addChild(button);
        this->addChild(menu, 10);
    }

    void onTrain(CCObject*) {
        auto play = PlayLayer::get();
        if (!play) return;
        // start on your deadliest percent for this level
        if (trainMode == 0) trainTarget = deadliest(levelKey(play->m_level));
        CoachTrain::create()->show();
    }
};

struct Topic { char const* keys; std::vector<char const*> replies; };
static const Topic TOPICS[] = {
    {"mini wave", {"Mini wave is twice as steep. Use tiny taps and keep your eyes a little ahead.", "Learn the click pattern slowly, then trust the rhythm. Overthinking kills mini wave.", "Practice it at a calm moment, not at the end of a long session.", "Aim to stay centered. Mini wave punishes riding the edges."}},
    {"straight fly|straightfly", {"Find your tapping speed in a test level. Keep it even, then nudge up or down.", "Tap lightly with small finger movements. Big presses make you drift."}},
    {"dual", {"Watch the side that is harder and let the other run on muscle memory.", "In asymmetric duals, learn the clicks as one rhythm, not two separate icons.", "Practice with start pos until your eyes know which side to watch.", "Count the clicks out loud so both icons share one pattern."}},
    {"wave", {"Aim for the middle of the gap with small, quick clicks.", "In tight wave, count your clicks in each section so you stop guessing.", "Stay loose. A stiff finger makes wave clicks uneven.", "Watch the gap ahead, since your icon will follow your clicks."}},
    {"ship", {"Short, even taps keep you level. Look ahead, not at your icon. Ease off before tight gaps so you don't overcorrect.", "Practice each gap entry. A good angle going in does most of the work.", "Try holding a steady flutter, then bend it up or down.", "After a gravity portal, take a moment to flip your controls in your head."}},
    {"ufo", {"Each click is one hop. Click a bit early and keep a steady rhythm.", "For tight UFO, remember where you should be at the top of each hop.", "Don't chase the gap. Plan one click ahead.", "Learn which clicks are quick doubles and which are single hops."}},
    {"ball", {"One click per switch. Say the clicks out loud to lock in the rhythm.", "Ball clicks usually follow the song. Listen for the pattern.", "Some ball parts need early clicks. Test both in practice.", "Watch for pads that switch gravity for you, so you don't click twice."}},
    {"robot", {"Hold length sets the height. Drill short and long holds separately.", "Release earlier than you think on low ceilings."}},
    {"spider", {"The teleport is instant, so memorize the click order.", "Chunk spider parts into groups of three or four clicks."}},
    {"swing", {"Flip early, because swing takes a moment to turn around. Small, steady clicks keep your path smooth.", "Stay near the middle with a steady tap, then adjust."}},
    {"cube", {"Learn where each click goes and notice which jumps are holds.", "For triple spikes, jump late enough to clear the far side. Practice the same cue every time.", "Check for orbs that need a fresh click instead of a hold.", "Mark the tricky jump with a landmark and click when you pass it."}},
    {"spam|cps|jitter", {"Spam only as fast as the part needs. Control beats speed.", "Stay relaxed. A tense arm slows you down. Stop if your hand or wrist hurts."}},
    {"memory|memori|memo ", {"Split it into short chunks and name each one. Recite them before you play.", "Watch a full clear a few times, then try to predict each click."}},
    {"sightread|sight read", {"Keep your eyes to the right of your icon and react to shapes, not details.", "Play lots of new easier levels. Sightreading grows with variety."}},
    {"timing|offset|sync|music", {"Match clicks to the beat. If the song feels late, check the music offset in options.", "Find the hard click's sound cue and use it every attempt.", "Turn click sounds on in your head: tap your desk along to the song.", "If one click is always late, aim to click it early on purpose."}},
    {"fps|lag|cbf|click between", {"Stable frames matter more than a huge number. Close background apps.", "Try the Click Between Steps option if a timing feels inconsistent. Check the rules of any list you want records on."}},
    {"ldm|deco|glow|visib", {"If decoration hides the path, try low detail mode or cut effects in options.", "Learn the gameplay shapes first, then the decoration stops mattering."}},
    {"hitbox", {"Spike hitboxes are smaller than they look. Saws can be tricky, so watch their centers.", "Use a hitbox viewer in practice to learn close calls."}},
    {"demon|extreme|insane|next level|which level", {"Move up in steps: easy, medium, hard, insane, then extreme demons.", "Pick a level slightly past your comfort zone that trains one weak skill."}},
    {"grief|slaughterhouse", {"For a huge level like that, build the skills on easier demons first, then learn it in short sections.", "Treat it as a long project. Count start pos runs as progress, not just percent from 0."}},
    {"chok|nerv|shak|scared|anxi", {"Do runs from the middle to the end until the ending feels boring.", "Breathe out slowly before the hard part. Keep your eyes on the next click, not the percent.", "Treat every attempt as practice. The percent takes care of itself.", "Play the ending more than the start so it feels familiar.", "Have a routine for the scary part: breathe, look ahead, click."}},
    {"fluke|consisten", {"A fluke shows you can. Now pass that part 5 times in a row to own it.", "Consistency comes from many clean repeats, not one lucky run."}},
    {"practice|start pos|startpos", {"Pass each part 5 times, link two parts, then add a third.", "Practice mode teaches the layout. Start pos teaches the real timing.", "Run from 0 to your hardest part, then from there to the end.", "Drill your weakest part first, while you're fresh."}},
    {"warm", {"Warm up with 10 minutes on an easier level that uses the same game modes.", "Do a few spam and timing drills before serious attempts."}},
    {"tired|tilt|mad|rage|angry|quit|burn", {"Take a 10 minute break. Tilted attempts build bad habits.", "It's fine to drop a level for a few days. You often come back better.", "Get some water, stretch and come back later.", "Set a stop time before you start, then stick to it."}},
    {"sleep|hand|finger|wrist|hurt|pain", {"Rest your hands every half hour. If pain sticks around, stop playing and get it checked.", "Good sleep helps you lock in what you practiced."}},
    {"stuck|hard|die|dying|improve|better", {"Put a start pos just before where you die and drill only that part.", "Watch your last few deaths. Early or late clicks? Fix that one thing.", "Lower the goal: just get one clean pass of that part.", "Ask me about the game mode you die in, like wave or ship."}},
    {"icon|cube skin|color", {"Pick a simple icon with colors that stand out. It's easier to track.", "The icon doesn't change your hitbox, so choose what you can see best."}},
    {"creat|editor|build", {"Building a layout teaches you how timings work. Test each part as you go.", "Use start pos triggers while building so you can test quickly."}},
    {"robtop|update", {"Updates can change mods, so check that your mods are up to date.", "If something breaks after an update, disable mods one at a time."}},
    {"crash|bug", {"Check the crash log in geode/crashlogs.", "Turn off other mods and add them back one by one."}},
    {"speed|fast|slow", {"For fast parts, look further ahead than usual.", "For slow parts, don't rush. Early clicks are the usual mistake."}},
    {"mini", {"Mini icons are smaller and jump differently. Use lighter taps.", "Practice mini parts on their own so the feel sticks."}},
    {"gravity|portal|transition", {"Start a bit before the portal and drill the switch.", "Know your first click after the portal before you enter it."}},
    {"ending|last|9", {"Start pos the last third and clear it many times.", "Near the end, keep your eyes on the next click, not the percent."}},
    {"goal|how long|attempts", {"Set a small goal per session, like one new run.", "Attempts vary a lot. Count progress in runs you can link."}},
    {"bored|fun", {"Play a few fun levels, then come back.", "Try building a short layout for a change."}},
    {"bye|goodbye|later", {"See you. Good luck on the runs!", "Later! Come back with a new best."}},
    {"hi |hello|hey|yo ", {"Hey! What are we working on today?", "Ready when you are. Which part is giving you trouble?", "Hi! Tell me the game mode or the percent you keep dying at.", "Yo! Ready to fix some runs?"}},
    {"thank|ty ", {"Anytime. Go get that completion.", "You're welcome. Tell me how the next session goes."}},
    {"who |your name", {"I'm your coach. I know practice, game modes and staying calm.", "Your coach. Ask me about the part that keeps killing you."}},
    {"yes|yea|yep|yeah|sure", {"Nice. What do you want to work on?", "Good. Tell me the part or game mode.", "Alright, what's the level?"}},
    {"no |nah|nope", {"No problem. What do you want to talk about then?", "That's fine. Tell me when something's giving you trouble."}},
    {"ok |okay|alright|cool|nice ", {"Cool. Ask me anything about your runs.", "Good. Want your stats? Just say stats."}},
    {"how are you|how r u|sup |wassup|whats up", {"Ready to coach. How are your runs going?", "Doing good. What are you grinding today?"}},
    {"lol|lmao|haha|bruh", {"Ha. Alright, back to the grind when you're ready.", "That kind of session, huh?"}},
    {"good|great|awesome|i did|i beat|beat it|new best|completed", {"Huge! What percent or level was it?", "Great work. Enjoy it, then pick your next goal.", "That's what practice does. What's next?"}},
    {"bad|sad|suck|trash|terrible|awful", {"One rough session doesn't erase what you've learned.", "Pick one small part and get a clean pass. Start from there."}},
    {"help|idk|dont know|what do", {"Say stats for your numbers, startpos for start pos advice, or name a game mode.", "Tell me where you die, or ask what you should practice."}},
    {"why", {"Usually it's timing or nerves. Which one feels closer?", "Check your last few deaths. Were your clicks early or late?"}},
    {"level|demon|extreme", {"Pick a level a bit above your best completion.", "Which part of it is the hardest for you?"}},
    {"love|like|favorite", {"Play what you enjoy. You practice more that way.", "Nice. What do you like about it?"}},
};

static std::string coachReply(std::string const& message) {
    static int last = -1;
    static std::mt19937 rng(std::random_device{}());
    auto q = " " + geode::utils::string::toLower(message) + " ";
    for (auto& ch : q) if (std::ispunct(static_cast<unsigned char>(ch))) ch = ' ';

    auto data = dataReply(q);
    if (!data.empty()) return data;

    int count = static_cast<int>(std::size(TOPICS));
    int found = -1;
    for (int i = 0; i < count && found < 0; i++) {
        std::string keys = TOPICS[i].keys;
        size_t start = 0;
        while (start <= keys.size()) {
            auto end = keys.find('|', start);
            if (end == std::string::npos) end = keys.size();
            if (q.find(" " + keys.substr(start, end - start)) != std::string::npos) { found = i; break; }
            start = end + 1;
        }
    }
    // "more" repeats the last topic
    if (found < 0 && q.find(" more ") != std::string::npos) found = last;
    if (found < 0) {
        static char const* FALLBACKS[] = {
            "Tell me more. Is it about a level, a game mode or how you're feeling?",
            "I'm not sure about that one. Try asking for your stats or startpos advice.",
            "Got it. What part of your runs should we look at?",
        };
        return FALLBACKS[rng() % 3];
    }
    last = found;
    auto& replies = TOPICS[found].replies;
    return replies[rng() % replies.size()];
}

static std::string chatTag() {
    static std::mt19937 rng(std::random_device{}());
    if (rng() % 5 != 0) return "";
    return std::string(" ") + voiceOf(currentCoach()).chat;
}

// AI chat goes through your own Cloudflare Worker, so there is no key in the mod.
static std::string const AI_SERVER = "https://gd-coach-chat.ezayissalomon352.workers.dev";

static bool aiOn() {
    return Mod::get()->getSettingValue<bool>("ai-chat") && AI_SERVER.starts_with("https://");
}

static web::WebRequest aiRequest(std::string const& message, std::string const& stats, char const* mode) {
    auto req = web::WebRequest();
    req.timeout(asp::Duration::fromSecs(25));
    req.bodyJSON(matjson::makeObject({
        {"coach", std::string(currentCoach().id)},
        {"message", message},
        {"stats", stats},
        {"mode", std::string(mode)},
    }));
    return req;
}

// ===== Click autopsy and ghost =====
// Kept only while you're in the level. Runs are compared by start point.
struct LabFrame { float t, x, y, rot; };
struct LabPress { float t; bool down; };
struct LabRun { std::vector<LabFrame> frames; std::vector<LabPress> presses; float end = 0.f; };

// the first click in the last second that differs from your furthest run
static std::string autopsy(LabRun const& now, LabRun const& best, int* offset = nullptr) {
    int timing = 0;
    float from = now.end - 1.f;
    float when = now.end + 1.f;
    std::string found;
    auto closest = [](std::vector<LabPress> const& list, LabPress const& p) {
        LabPress const* match = nullptr;
        for (auto& q : list) {
            if (q.down != p.down || std::abs(q.t - p.t) > .2f) continue;
            if (!match || std::abs(q.t - p.t) < std::abs(match->t - p.t)) match = &q;
        }
        return match;
    };
    for (auto& p : now.presses) {
        if (p.t < from || p.t >= when) continue;
        auto match = closest(best.presses, p);
        char const* verb = p.down ? "pressed" : "released";
        if (!match) {
            timing = 0;
            found = fmt::format("You {} when your best run didn't.", verb);
        } else {
            int ms = static_cast<int>(std::round((p.t - match->t) * 1000.f));
            if (std::abs(ms) < 35) continue;
            timing = ms;
            found = fmt::format("You {} {} ms {} than in your best run.", verb, std::abs(ms), ms > 0 ? "later" : "earlier");
        }
        when = p.t;
    }
    // clicks your best run made that you skipped
    for (auto& p : best.presses) {
        if (p.t < from || p.t > now.end - .2f || p.t >= when) continue;
        if (closest(now.presses, p)) continue;
        timing = 0;
        found = fmt::format("You missed a {} that your best run made.", p.down ? "press" : "release");
        when = p.t;
    }
    if (offset) *offset = timing;
    if (found.empty()) return "Your last clicks matched your best run closely. Check your position going into this part.";
    return fmt::format("{} That was {:.2f} s before you died.", found, std::max(0.f, now.end - when));
}

// ===== Reading the level: what is around the spot where you died =====
static char const* objectName(GameObject* o) {
    // speed portals share a type with triggers, so go by ID
    switch (o->m_objectID) {
        case 200: return "0.5x speed portal";
        case 201: return "1x speed portal";
        case 202: return "2x speed portal";
        case 203: return "3x speed portal";
        case 1334: return "4x speed portal";
        default: break;
    }
    switch (o->m_objectType) {
        case GameObjectType::Solid: return "block";
        case GameObjectType::Slope: return "slope";
        case GameObjectType::Hazard:
        case GameObjectType::AnimatedHazard: return "hazard";
        case GameObjectType::YellowJumpPad: return "yellow pad";
        case GameObjectType::PinkJumpPad: return "pink pad";
        case GameObjectType::RedJumpPad: return "red pad";
        case GameObjectType::GravityPad: return "blue gravity pad";
        case GameObjectType::YellowJumpRing: return "yellow orb";
        case GameObjectType::PinkJumpRing: return "pink orb";
        case GameObjectType::RedJumpRing: return "red orb";
        case GameObjectType::GravityRing: return "blue gravity orb";
        case GameObjectType::GreenRing: return "green orb";
        case GameObjectType::DropRing: return "black orb";
        case GameObjectType::DashRing: return "dash orb";
        case GameObjectType::GravityDashRing: return "gravity dash orb";
        case GameObjectType::CubePortal: return "cube portal";
        case GameObjectType::ShipPortal: return "ship portal";
        case GameObjectType::BallPortal: return "ball portal";
        case GameObjectType::UfoPortal: return "ufo portal";
        case GameObjectType::WavePortal: return "wave portal";
        case GameObjectType::RobotPortal: return "robot portal";
        case GameObjectType::SpiderPortal: return "spider portal";
        case GameObjectType::SwingPortal: return "swing portal";
        case GameObjectType::InverseGravityPortal: return "upside-down gravity portal";
        case GameObjectType::NormalGravityPortal: return "normal gravity portal";
        case GameObjectType::MiniSizePortal: return "mini portal";
        case GameObjectType::RegularSizePortal: return "normal size portal";
        case GameObjectType::DualPortal: return "dual portal";
        case GameObjectType::SoloPortal: return "single portal";
        default: return nullptr; // decoration and everything else
    }
}

// positions are in blocks (30 units) from where you died
static std::string sceneAt(CCArray* objects, CCPoint death, GameObject* killer) {
    struct Item { float x, y; char const* name; };
    std::vector<Item> key, blocks;
    if (objects) {
        for (unsigned int i = 0; i < objects->count(); i++) {
            auto o = static_cast<GameObject*>(objects->objectAtIndex(i));
            float x = (o->getPositionX() - death.x) / 30.f;
            float y = (o->getPositionY() - death.y) / 30.f;
            if (x < -6.f || x > 8.f || std::abs(y) > 6.f) continue;
            auto name = objectName(o);
            if (!name) continue;
            bool solid = o->m_objectType == GameObjectType::Solid || o->m_objectType == GameObjectType::Slope;
            if (!solid) key.push_back({x, y, name});
            else if (x > -3.f && x < 4.f && std::abs(y) < 3.f) blocks.push_back({x, y, name});
        }
    }
    // keep the closest ones, then list them left to right
    auto trim = [](std::vector<Item>& list, size_t most) {
        std::sort(list.begin(), list.end(), [](Item const& a, Item const& b) {
            return a.x * a.x + a.y * a.y < b.x * b.x + b.y * b.y;
        });
        if (list.size() > most) list.resize(most);
    };
    trim(key, 25);
    trim(blocks, 15);
    key.insert(key.end(), blocks.begin(), blocks.end());
    std::sort(key.begin(), key.end(), [](Item const& a, Item const& b) { return a.x < b.x; });

    std::string out = "Level layout near the death, as (x,y) in blocks from the player: +x ahead, +y higher.";
    if (killer && objectName(killer)) {
        out += fmt::format(" Killed by: {} at ({:.1f},{:.1f}).", objectName(killer),
            (killer->getPositionX() - death.x) / 30.f, (killer->getPositionY() - death.y) / 30.f);
    }
    for (auto& i : key) out += fmt::format(" {}({:.1f},{:.1f});", i.name, i.x, i.y);
    return out;
}

// ===== Follow-up questions: the last few exchanges go along with each new one =====
struct ChatLog {
    std::vector<std::pair<std::string, std::string>> turns;
    void add(std::string const& question, std::string const& reply) {
        // shorten long replies without cutting a character in half
        size_t end = std::min<size_t>(reply.size(), 300);
        while (end > 0 && end < reply.size() && (reply[end] & 0xC0) == 0x80) end--;
        turns.push_back({question, reply.substr(0, end)});
        if (turns.size() > 3) turns.erase(turns.begin());
    }
    std::string text() const {
        if (turns.empty()) return "";
        std::string out = "\nEarlier in this conversation (the new message may follow up on it):";
        for (auto& [q, a] : turns) out += "\nPlayer: " + q + "\nCoach: " + a;
        return out;
    }
};

// ===== Early or late tracker =====
static char const* TIMING_MODES[] = {"cube", "ship", "ufo", "ball", "wave", "robot", "spider", "swing"};

// one row per game mode: {early, late, total ms early, total ms late}
static std::vector<std::vector<int>> loadTiming(std::string const& key) {
    auto rows = Mod::get()->getSavedValue<std::vector<std::vector<int>>>("timing-" + key);
    rows.resize(8);
    for (auto& r : rows) r.resize(4);
    return rows;
}

static void addTiming(std::string const& key, std::string const& mode, int ms) {
    if (ms == 0) return;
    auto rows = loadTiming(key);
    for (int i = 0; i < 8; i++) {
        if (!mode.ends_with(TIMING_MODES[i])) continue; // mini counts with its mode
        int side = ms > 0 ? 1 : 0;
        rows[i][side]++;
        rows[i][side + 2] += std::abs(ms);
        Mod::get()->setSavedValue("timing-" + key, rows);
        return;
    }
}

static std::string timingText(std::string const& key) {
    auto rows = loadTiming(key);
    std::string out;
    int early = 0, late = 0;
    for (int i = 0; i < 8; i++) {
        int e = rows[i][0], l = rows[i][1];
        if (e + l == 0) continue;
        early += e;
        late += l;
        out += fmt::format("\n<cy>{}</c>: {} early", TIMING_MODES[i], e);
        if (e) out += fmt::format(" (avg {} ms)", rows[i][2] / e);
        out += fmt::format(", {} late", l);
        if (l) out += fmt::format(" (avg {} ms)", rows[i][3] / l);
    }
    int total = early + late;
    if (total == 0) {
        return "No timing data yet. Get a good run, then die earlier than that on later tries.";
    }
    std::string verdict = "Keep playing. I need at least 10 mistimed clicks to call a habit.";
    if (total >= 10) {
        if (late * 100 >= total * 65) verdict = "<cr>You usually click late.</c> Try reacting a little sooner.";
        else if (early * 100 >= total * 65) verdict = "<cr>You usually click early.</c> Wait a little longer.";
        else verdict = "<cg>No clear habit:</c> your mistakes go both ways. Focus on a steady rhythm.";
    }
    return verdict + "\n\nCompared with your best run (presses and releases):" + out;
}

// ===== Progress since last session =====
static std::string progressText(std::string const& key) {
    std::vector<std::vector<int>> sessions;
    for (auto& s : Mod::get()->getSavedValue<Sessions>(key)) if (!s.empty()) sessions.push_back(s);
    if (sessions.size() < 2) return "Play two sessions from 0% on this level to compare them.";
    auto& before = sessions[sessions.size() - 2];
    auto& now = sessions.back();

    // the section that was hardest last time (needs 5 runs to reach it)
    auto rate = [](std::vector<int> const& runs, int section, int& reached) {
        int died = 0;
        reached = 0;
        for (int p : runs) {
            if (p / 5 >= section) reached++;
            if (p / 5 == section) died++;
        }
        return reached ? died * 100 / reached : 0;
    };
    int worst = -1, worstRate = 0;
    for (int i = 0; i < 20; i++) {
        int reached = 0;
        int r = rate(before, i, reached);
        if (reached >= 5 && r > worstRate) { worstRate = r; worst = i; }
    }

    auto out = fmt::format(
        "Last session vs the one before:\n\nRuns: {} (was {})\nBest: {}% (was {}%)\nAverage: {}% (was {}%)",
        now.size(), before.size(),
        *std::max_element(now.begin(), now.end()), *std::max_element(before.begin(), before.end()),
        average(now, 0, now.size()), average(before, 0, before.size())
    );
    if (worst >= 0) {
        int reached = 0;
        int r = rate(now, worst, reached);
        out += fmt::format("\n\nOld weak spot {}-{}%: death rate was {}%", worst * 5, worst * 5 + 5, worstRate);
        out += reached >= 5 ? fmt::format(", now {}%.", r) : ". Not enough runs got there this time.";
    }
    return out;
}

// ===== Recorded runs for Run review (starred ones are saved) =====
struct RunClip {
    std::string level, mode, note, scene;
    int percent = 0;
    bool kept = false;
    LabRun run, best;
};
static std::vector<RunClip> s_clips;
static std::vector<int> s_sessionRuns;
static std::string s_sessionLevel;

// keeps only the part of a run between two times
static LabRun slice(LabRun const& run, float from, float to) {
    LabRun out;
    out.end = run.end;
    for (auto& f : run.frames) if (f.t >= from && f.t <= to) out.frames.push_back(f);
    for (auto& p : run.presses) if (p.t >= from && p.t <= to) out.presses.push_back(p);
    return out;
}

static void packRun(std::vector<float>& out, LabRun const& run) {
    out.push_back(run.end);
    out.push_back(static_cast<float>(run.frames.size()));
    for (auto& f : run.frames) out.insert(out.end(), {f.t, f.x, f.y, f.rot});
    out.push_back(static_cast<float>(run.presses.size()));
    for (auto& p : run.presses) out.insert(out.end(), {p.t, p.down ? 1.f : 0.f});
}

static bool unpackRun(std::vector<float> const& in, size_t& at, LabRun& run) {
    if (at + 2 > in.size()) return false;
    run.end = in[at++];
    size_t frames = static_cast<size_t>(in[at++]);
    if (at + frames * 4 + 1 > in.size()) return false;
    for (size_t i = 0; i < frames; i++, at += 4) run.frames.push_back({in[at], in[at + 1], in[at + 2], in[at + 3]});
    size_t presses = static_cast<size_t>(in[at++]);
    if (at + presses * 2 > in.size()) return false;
    for (size_t i = 0; i < presses; i++, at += 2) run.presses.push_back({in[at], in[at + 1] > .5f});
    return true;
}

static void writeKept() {
    std::vector<std::vector<std::string>> text;
    std::vector<std::vector<float>> numbers;
    for (auto& c : s_clips) {
        if (!c.kept) continue;
        text.push_back({c.level, c.mode, c.note, c.scene});
        std::vector<float> n{static_cast<float>(c.percent)};
        packRun(n, c.run);
        packRun(n, c.best);
        numbers.push_back(n);
    }
    Mod::get()->setSavedValue("kept-text", text);
    Mod::get()->setSavedValue("kept-numbers", numbers);
}

// puts saved runs at the front of the list, once per game launch
static void loadKept() {
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    auto text = Mod::get()->getSavedValue<std::vector<std::vector<std::string>>>("kept-text");
    auto numbers = Mod::get()->getSavedValue<std::vector<std::vector<float>>>("kept-numbers");
    std::vector<RunClip> kept;
    for (size_t i = 0; i < text.size() && i < numbers.size(); i++) {
        if (text[i].size() < 4 || numbers[i].empty()) continue;
        RunClip c;
        c.level = text[i][0];
        c.mode = text[i][1];
        c.note = text[i][2];
        c.scene = text[i][3];
        c.kept = true;
        c.percent = static_cast<int>(numbers[i][0]);
        size_t at = 1;
        if (!unpackRun(numbers[i], at, c.run) || !unpackRun(numbers[i], at, c.best)) continue;
        if (c.run.frames.size() >= 2) kept.push_back(std::move(c));
    }
    s_clips.insert(s_clips.begin(), kept.begin(), kept.end());
}

static void saveClip(std::string const& level, int percent, std::string const& mode, LabRun const& run, LabRun const* best, std::string const& scene = "") {
    loadKept();
    if (level != s_sessionLevel) {
        s_sessionLevel = level;
        s_sessionRuns.clear();
    }
    s_sessionRuns.push_back(percent);

    RunClip clip;
    clip.level = level;
    clip.percent = percent;
    clip.mode = mode;
    clip.scene = scene;
    clip.run = slice(run, run.end - 3.f, run.end);
    if (best && best->end > run.end + .25f) {
        clip.best = slice(*best, run.end - 3.f, run.end + .5f);
        clip.note = autopsy(run, *best);
    }
    if (clip.run.frames.size() < 2) return;
    s_clips.push_back(std::move(clip));
    // keep 10 unstarred runs; starred ones don't count
    auto loose = [](RunClip const& c) { return !c.kept; };
    if (std::count_if(s_clips.begin(), s_clips.end(), loose) > 10) {
        s_clips.erase(std::find_if(s_clips.begin(), s_clips.end(), loose));
    }
}

class $modify(LabPlayLayer, PlayLayer) {
    struct Fields {
        LabRun now;
        std::map<int, LabRun> best;
        int start = 0;
        size_t ghostAt = 0;
        CCSprite* ghost = nullptr;
    };

    bool labActive() {
        return m_level && m_player1 && !m_isPracticeMode && !m_level->isPlatformer();
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        auto f = m_fields.self();
        f->now = LabRun();
        f->start = this->getCurrentPercentInt();
        f->ghostAt = 0;
        if (f->ghost) f->ghost->setVisible(false);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!this->labActive() || m_player1->m_isDead) return;
        auto f = m_fields.self();
        float t = static_cast<float>(m_gameState.m_levelTime);
        if (f->now.frames.empty() || t - f->now.frames.back().t >= 1.f / 60.f) {
            f->now.frames.push_back({t, m_player1->getPositionX(), m_player1->getPositionY(), m_player1->getRotation()});
        }
        this->moveGhost(t);
    }

    void moveGhost(float t) {
        auto f = m_fields.self();
        auto it = f->best.find(f->start);
        bool on = Mod::get()->getSettingValue<bool>("ghost") && it != f->best.end();
        if (on) {
            auto& frames = it->second.frames;
            while (f->ghostAt < frames.size() && frames[f->ghostAt].t < t) f->ghostAt++;
            on = f->ghostAt < frames.size();
            if (on) {
                if (!f->ghost) {
                    f->ghost = CCSprite::createWithSpriteFrameName("player_01_001.png");
                    if (!f->ghost) return;
                    f->ghost->setOpacity(100);
                    f->ghost->setColor({120, 255, 120});
                    m_objectLayer->addChild(f->ghost, 1000);
                }
                auto& frame = frames[f->ghostAt];
                f->ghost->setPosition({frame.x, frame.y});
                f->ghost->setRotation(frame.rot);
            }
        }
        if (f->ghost) f->ghost->setVisible(on);
    }

    // keep the furthest run from this start point
    void keepIfBest() {
        auto f = m_fields.self();
        auto& best = f->best[f->start];
        if (f->now.end > best.end) best = f->now;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool wasDead = player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        if (wasDead || !player->m_isDead || !this->labActive()) return;
        auto f = m_fields.self();
        f->now.end = static_cast<float>(m_gameState.m_levelTime);
        auto it = f->best.find(f->start);
        if (it != f->best.end() && it->second.end > f->now.end + .25f) {
            int offset = 0;
            autopsy(f->now, it->second, &offset);
            addTiming(levelKey(m_level), modeOf(player), offset);
            Mod::get()->setSavedValue<std::string>("autopsy", fmt::format(
                "<cy>{} - died at {}%</c>\n\n{}", std::string(m_level->m_levelName),
                this->getCurrentPercentInt(), autopsy(f->now, it->second)
            ));
        }
        saveClip(
            std::string(m_level->m_levelName), this->getCurrentPercentInt(), modeOf(player),
            f->now, it != f->best.end() ? &it->second : nullptr,
            sceneAt(m_objects, player->getPosition(), object)
        );
        this->keepIfBest();
    }

    void levelComplete() {
        if (this->labActive()) {
            m_fields->now.end = static_cast<float>(m_gameState.m_levelTime);
            saveClip(std::string(m_level->m_levelName), 100, modeOf(m_player1), m_fields->now, nullptr);
            this->keepIfBest();
        }
        PlayLayer::levelComplete();
    }
};

class $modify(LabGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        auto play = PlayLayer::get();
        if (!play || static_cast<GJBaseGameLayer*>(play) != this || !isPlayer1 || button != 1) return;
        static_cast<LabPlayLayer*>(play)->m_fields->now.presses.push_back(
            {static_cast<float>(m_gameState.m_levelTime), down}
        );
    }
};

static std::string autopsyText() {
    auto text = Mod::get()->getSavedValue<std::string>("autopsy");
    if (!text.empty()) return text;
    return "No autopsy yet. Get one good run, then die earlier than that on another try. Practice mode doesn't count.";
}

// ===== AI level debrief, with chat =====
class CoachDebrief : public Popup {
    async::TaskHolder<web::WebResponse> m_ai;
    CCNode* m_text = nullptr;
    TextInput* m_input = nullptr;
    std::string m_data;
    ChatLog m_log;
    bool m_busy = false;

    bool init() {
        if (!Popup::init(420.f, 260.f)) return false;
        this->setTitle("Level debrief");
        auto key = lastKey();
        if (key.empty()) {
            this->setText("Play a level first.");
            return true;
        }
        auto backup = planText(key) + "\n\n" + autopsyText();
        if (!aiOn()) {
            this->setText(backup + "\n\nTurn on AI chat in the mod settings for an AI debrief.");
            return true;
        }
        m_data = dataReply("what should i practice") + "\n" + backup + "\n" + progressText(key) + "\n" + timingText(key);
        loadKept();
        auto name = Mod::get()->getSavedValue<std::string>("name-" + key);
        for (auto it = s_clips.rbegin(); it != s_clips.rend(); ++it) {
            if (it->level != name || it->scene.empty()) continue;
            m_data += "\n" + it->scene;
            break;
        }

        m_input = TextInput::create(280.f, "Ask about the debrief", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setMaxCharCount(150);
        m_input->setPosition({175.f, 32.f});
        m_mainLayer->addChild(m_input);
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto send = CCMenuItemSpriteExtra::create(
            cleanButton("Send", 60.f), this, menu_selector(CoachDebrief::onSend)
        );
        send->setPosition({365.f, 32.f});
        menu->addChild(send);

        this->request("Debrief my level.", "debrief", backup);
        return true;
    }

    void request(std::string const& message, char const* mode, std::string const& backup) {
        auto req = aiRequest(message, m_data + m_log.text(), mode);
        m_busy = true;
        this->setText("Your coach is writing...");
        m_ai.spawn(req.post(AI_SERVER), [this, message, backup](web::WebResponse res) {
            m_busy = false;
            auto json = res.json().unwrapOr(matjson::Value());
            auto reply = json["reply"].asString().unwrapOr("");
            if (!res.ok() || reply.empty()) {
                this->setText(backup + fmt::format("\n\n(AI unavailable, error {})", res.code()));
                return;
            }
            m_log.add(message, reply);
            this->setText("(AI) " + reply);
        });
    }

    void onSend(CCObject*) {
        std::string message = m_input->getString();
        if (message.empty() || m_busy) return;
        m_input->setString("");
        this->request(message, "chat", "I couldn't answer that. Try again.");
    }

    void setText(std::string const& text) {
        if (m_text) m_text->removeFromParent();
        m_text = MDTextArea::create(text, {380.f, 150.f});
        m_text->setAnchorPoint({.5f, .5f});
        m_text->setPosition({210.f, 135.f});
        m_mainLayer->addChild(m_text);
    }

public:
    static CoachDebrief* create() {
        auto ret = new CoachDebrief();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ===== Run review: replay a recorded run and ask your coach about it =====
class RunReview : public Popup {
    async::TaskHolder<web::WebResponse> m_ai;
    size_t m_index = 0;
    float m_time = 0.f;
    CCLabelBMFont* m_head = nullptr;
    CCLabelBMFont* m_status = nullptr;
    CCDrawNode* m_path = nullptr;
    CCDrawNode* m_dot = nullptr;
    CCNode* m_answer = nullptr;
    TextInput* m_input = nullptr;
    bool m_session = false; // what Send asks about: this run or the whole session
    ChatLog m_log;
    CCMenuItemSpriteExtra* m_keep = nullptr;
    float m_minX = 0.f, m_minY = 0.f, m_scaleX = 1.f, m_scaleY = 1.f;

    CCPoint at(LabFrame const& f) {
        return {30.f + (f.x - m_minX) * m_scaleX, 108.f + (f.y - m_minY) * m_scaleY};
    }

    static LabFrame const& frameAt(LabRun const& run, float t) {
        for (auto& f : run.frames) if (f.t >= t) return f;
        return run.frames.back();
    }

    bool init() {
        if (!Popup::init(420.f, 270.f)) return false;
        this->setTitle("Run review");
        loadKept();
        if (s_clips.empty()) {
            auto label = CCLabelBMFont::create("No runs recorded yet.\nPlay a level in normal mode first.", "bigFont.fnt");
            label->setScale(.4f);
            label->setPosition({210.f, 135.f});
            m_mainLayer->addChild(label);
            return true;
        }
        m_index = s_clips.size() - 1;

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto add = [&](char const* name, float width, CCPoint pos, SEL_MenuHandler callback) {
            auto button = CCMenuItemSpriteExtra::create(cleanButton(name, width), this, callback);
            button->setPosition(pos);
            menu->addChild(button);
        };
        add("<", 34.f, {30.f, 225.f}, menu_selector(RunReview::onPrev));
        add(">", 34.f, {390.f, 225.f}, menu_selector(RunReview::onNext));
        add("Ask run", 110.f, {80.f, 25.f}, menu_selector(RunReview::onAskRun));
        add("Ask session", 120.f, {210.f, 25.f}, menu_selector(RunReview::onAskSession));
        add("Replay", 110.f, {340.f, 25.f}, menu_selector(RunReview::onReplay));
        m_keep = CCMenuItemSpriteExtra::create(cleanButton("Keep", 60.f), this, menu_selector(RunReview::onKeep));
        m_keep->setPosition({380.f, 252.f});
        menu->addChild(m_keep);

        m_head = CCLabelBMFont::create("", "goldFont.fnt");
        m_head->setPosition({210.f, 225.f});
        m_mainLayer->addChild(m_head);
        m_status = CCLabelBMFont::create("", "chatFont.fnt");
        m_status->setPosition({210.f, 90.f});
        m_mainLayer->addChild(m_status);
        m_path = CCDrawNode::create();
        m_mainLayer->addChild(m_path);
        m_dot = CCDrawNode::create();
        m_dot->drawDot({0.f, 0.f}, 5.f, {1.f, 1.f, 1.f, 1.f});
        m_mainLayer->addChild(m_dot);

        m_input = TextInput::create(280.f, "Ask: how do I fix this?", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setMaxCharCount(150);
        m_input->setPosition({175.f, 60.f});
        m_mainLayer->addChild(m_input);
        add("Send", 60.f, {365.f, 60.f}, menu_selector(RunReview::onSend));

        this->showRun();
        this->schedule(schedule_selector(RunReview::tick));
        return true;
    }

    void showRun() {
        m_ai.cancel();
        m_session = false;
        m_log = ChatLog();
        auto& clip = s_clips[m_index];
        m_keep->setNormalImage(cleanButton(clip.kept ? "Unkeep" : "Keep", 60.f));
        m_head->setString(fmt::format("Run {}/{}: {}% ({})", m_index + 1, s_clips.size(), clip.percent, clip.mode).c_str());
        m_head->limitLabelWidth(300.f, .7f, .2f);

        // fit both paths into the box
        float minX = clip.run.frames.front().x, maxX = minX;
        float minY = clip.run.frames.front().y, maxY = minY;
        for (auto* run : {&clip.run, &clip.best}) {
            for (auto& f : run->frames) {
                minX = std::min(minX, f.x);
                maxX = std::max(maxX, f.x);
                minY = std::min(minY, f.y);
                maxY = std::max(maxY, f.y);
            }
        }
        m_minX = minX;
        m_minY = minY;
        m_scaleX = 360.f / std::max(1.f, maxX - minX);
        m_scaleY = 90.f / std::max(90.f, maxY - minY);

        m_path->clear();
        auto line = [&](LabRun const& run, ccColor4F color) {
            for (size_t i = 1; i < run.frames.size(); i++) {
                m_path->drawSegment(this->at(run.frames[i - 1]), this->at(run.frames[i]), 1.f, color);
            }
        };
        line(clip.best, {.3f, .9f, .4f, .6f});
        line(clip.run, {1.f, .8f, .2f, 1.f});
        // blue dots are presses, red dots are releases
        for (auto& p : clip.run.presses) {
            ccColor4F color = p.down ? ccColor4F{.3f, .7f, 1.f, 1.f} : ccColor4F{1.f, .3f, .3f, 1.f};
            m_path->drawDot(this->at(frameAt(clip.run, p.t)), 3.f, color);
        }
        this->onReplay(nullptr);
    }

    void tick(float dt) {
        if (s_clips.empty() || !m_path->isVisible()) return;
        auto& run = s_clips[m_index].run;
        m_time += dt * .5f; // half speed
        if (m_time > run.end + .4f) m_time = run.frames.front().t;
        float t = std::min(m_time, run.end);
        m_dot->setPosition(this->at(frameAt(run, t)));
        bool holding = false;
        for (auto& p : run.presses) if (p.t <= t) holding = p.down;
        m_status->setString(fmt::format(
            "{:.2f} s before death   {}", std::max(0.f, run.end - t), holding ? "HOLDING" : "released"
        ).c_str());
        m_status->setScale(.6f);
    }

    void showReplay(bool on) {
        m_path->setVisible(on);
        m_dot->setVisible(on);
        m_status->setVisible(on);
        if (m_answer) {
            m_answer->removeFromParent();
            m_answer = nullptr;
        }
    }

    void onReplay(CCObject*) {
        this->showReplay(true);
        m_time = s_clips[m_index].run.frames.front().t;
    }

    void onPrev(CCObject*) {
        m_index = (m_index + s_clips.size() - 1) % s_clips.size();
        this->showRun();
    }

    void onNext(CCObject*) {
        m_index = (m_index + 1) % s_clips.size();
        this->showRun();
    }

    void answer(std::string const& text) {
        this->showReplay(false);
        m_answer = MDTextArea::create(text, {370.f, 125.f});
        m_answer->setAnchorPoint({.5f, .5f});
        m_answer->setPosition({210.f, 145.f});
        m_mainLayer->addChild(m_answer);
    }

    void onKeep(CCObject*) {
        auto& clip = s_clips[m_index];
        auto count = std::count_if(s_clips.begin(), s_clips.end(), [](RunClip const& c) { return c.kept; });
        if (!clip.kept && count >= 10) {
            coachNotify("You can keep 10 runs. Unkeep one first.");
            return;
        }
        clip.kept = !clip.kept;
        m_keep->setNormalImage(cleanButton(clip.kept ? "Unkeep" : "Keep", 60.f));
        writeKept();
    }

    static std::string clicks(LabRun const& run, float death, float deathX) {
        std::string out;
        for (auto& p : run.presses) {
            if (p.t < death - 2.f) continue;
            out += fmt::format(" {} {:.2f}s", p.down ? "press" : "release", death - p.t);
            // same block coordinates as the level layout
            if (!run.frames.empty()) out += fmt::format(" at x={:.1f}", (frameAt(run, p.t).x - deathX) / 30.f);
            out += ";";
            if (out.size() > 500) break;
        }
        return out.empty() ? " none" : out;
    }

    void ask(std::string const& data, std::string const& fallback, char const* standard) {
        if (!aiOn()) {
            this->answer(fallback + "\n\nTurn on AI chat in the mod settings to ask your coach.");
            return;
        }
        std::string question = m_input->getString();
        if (question.empty()) question = standard;
        auto req = aiRequest(question, data + m_log.text(), "chat");
        this->answer("Your coach is looking at it...");
        m_ai.spawn(req.post(AI_SERVER), [this, question, fallback](web::WebResponse res) {
            auto json = res.json().unwrapOr(matjson::Value());
            auto reply = json["reply"].asString().unwrapOr("");
            if (!res.ok() || reply.empty()) {
                this->answer(fallback + fmt::format("\n\n(AI unavailable, error {})", res.code()));
                return;
            }
            m_log.add(question, reply);
            this->answer(std::string(currentCoach().name) + ": " + reply);
        });
    }

    // sends the typed question about whatever was asked about last
    void onSend(CCObject*) {
        if (m_input->getString().empty()) return;
        if (m_session) this->onAskSession(nullptr);
        else this->onAskRun(nullptr);
        m_input->setString("");
    }

    void onAskRun(CCObject*) {
        m_session = false;
        auto& clip = s_clips[m_index];
        auto note = clip.note.empty() ? std::string("No further run to compare with.") : clip.note;
        auto data = fmt::format(
            "One recorded run. Level: {}. Died at {}% in {}. {}\nTimes are seconds before death.\nThis run:{}",
            clip.level, clip.percent, clip.mode, note, clicks(clip.run, clip.run.end, clip.run.frames.back().x)
        );
        if (!clip.best.frames.empty()) data += "\nBest run at the same spot:" + clicks(clip.best, clip.run.end, clip.run.frames.back().x);
        if (!clip.scene.empty()) data += "\n" + clip.scene;
        this->ask(data, fmt::format("Died at {}% in {}.\n{}", clip.percent, clip.mode, note), "How do I fix this run?");
    }

    void onAskSession(CCObject*) {
        m_session = true;
        std::string list;
        size_t from = s_sessionRuns.size() > 50 ? s_sessionRuns.size() - 50 : 0;
        for (size_t i = from; i < s_sessionRuns.size(); i++) list += fmt::format(" {}", s_sessionRuns[i]);
        int best = *std::max_element(s_sessionRuns.begin(), s_sessionRuns.end());
        auto summary = fmt::format("Level: {}. Runs: {}. Best: {}%.", s_sessionLevel, s_sessionRuns.size(), best);
        this->ask(
            "Play session. " + summary + "\nPercent reached in each run, oldest first:" + list,
            summary, "How did my session go and what should I fix?"
        );
    }

public:
    static RunReview* create() {
        auto ret = new RunReview();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ===== Coach menu: similar features grouped together =====
class CoachHub : public Popup {
    bool init() {
        if (!Popup::init(420.f, 260.f)) return false;
        this->setTitle("Coach menu");
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);

        static char const* HEADS[] = {"Analyze", "Train", "Progress"};
        static char const* NAMES[3][5] = {
            {"Stats", "Click autopsy", "Graphs", "AI debrief", "Early/late"},
            {"Training", "Practice plan", "Daily", "Run review"},
            {"Levels", "Achievements", "Certificate", "Mood", "Since last"},
        };
        for (int col = 0; col < 3; col++) {
            float x = 75.f + col * 135.f;
            auto head = CCLabelBMFont::create(HEADS[col], "goldFont.fnt");
            head->setScale(.6f);
            head->setPosition({x, 200.f});
            m_mainLayer->addChild(head);
            for (int row = 0; row < 5; row++) {
                if (!NAMES[col][row]) continue;
                auto button = CCMenuItemSpriteExtra::create(
                    cleanButton(NAMES[col][row], 120.f), this, menu_selector(CoachHub::onItem)
                );
                button->setTag(col * 10 + row);
                button->setPosition({x, 165.f - row * 36.f});
                menu->addChild(button);
            }
        }
        return true;
    }

    void page(std::string const& text, char const* title) {
        CoachWalkthrough::create({text}, title)->show();
    }

    void onItem(CCObject* sender) {
        auto key = lastKey();
        std::string none = "Play a level first.";
        switch (sender->getTag()) {
            case 0: {
                auto play = PlayLayer::get();
                if (play) CoachStats::create(play->m_level)->show();
                else this->page("Open this from the pause menu inside a level.", "Stats");
                break;
            }
            case 1: this->page(autopsyText(), "Click autopsy"); break;
            case 2:
                if (key.empty()) this->page(none, "Graphs");
                else CoachGraph::create()->show();
                break;
            case 3: CoachDebrief::create()->show(); break;
            case 10: CoachTrain::create()->show(); break;
            case 11: this->page(key.empty() ? none : planText(key), "Practice plan"); break;
            case 12: this->page(dailyText(), "Daily challenge"); break;
            case 13: RunReview::create()->show(); break;
            case 4: this->page(key.empty() ? none : timingText(key), "Early or late"); break;
            case 24: this->page(key.empty() ? none : progressText(key), "Since last session"); break;
            case 20: CoachWalkthrough::create(levelPages(), "Your levels")->show(); break;
            case 21: this->page(achievementText(), "Achievements"); break;
            case 22: {
                auto cert = Mod::get()->getSavedValue<std::string>("last-cert");
                this->page(cert.empty() ? std::string("Beat a level from 0% to earn a certificate.") : cert, "Certificate");
                break;
            }
            case 23: {
                static char const* MOODS[] = {
                    "<cr>Coach is worried.</c> Your recent runs dropped. Take a short break.",
                    "<cy>Coach is calm.</c> Keep stacking good runs.",
                    "<cg>Coach is hyped!</c> Your recent runs are climbing.",
                };
                this->page(key.empty() ? none : std::string(MOODS[mood(key) + 1]), "Mood");
                break;
            }
        }
    }

public:
    static CoachHub* create() {
        auto ret = new CoachHub();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(HubPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        float size = setting("button-size");
        auto button = CCMenuItemSpriteExtra::create(
            cleanButton("Menu", size), this, menu_selector(HubPauseLayer::onHub)
        );
        auto menu = CCMenu::create();
        menu->setID("hub-menu"_spr);
        menu->setPosition({CCDirector::get()->getWinSize().width - size * 1.5f - 18.f, size * 1.5f + 22.f});
        menu->addChild(button);
        this->addChild(menu, 10);
    }

    void onHub(CCObject*) {
        CoachHub::create()->show();
    }
};

class CoachChat : public Popup {
    async::TaskHolder<web::WebResponse> m_ai;
    TextInput* m_input = nullptr;
    CCNode* m_text = nullptr;
    ChatLog m_log;

    bool init() {
        if (!Popup::init(420.f, 260.f)) return false;
        auto& c = currentCoach();
        this->setTitle(fmt::format("Chat with {}", c.name).c_str());
        auto size = m_mainLayer->getContentSize();

        if (aiOn()) {
            auto note = CCLabelBMFont::create("AI coach, not the real player", "chatFont.fnt");
            note->setScale(.45f);
            note->setOpacity(150);
            note->setPosition({m_mainLayer->getContentSize().width / 2, 12.f});
            m_mainLayer->addChild(note);
        }
        m_input = TextInput::create(280.f, "Ask about a strategy", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setMaxCharCount(150);
        m_input->setPosition({size.width / 2 - 40.f, 35.f});
        m_mainLayer->addChild(m_input);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto send = CCMenuItemSpriteExtra::create(
            cleanButton("Send", 60.f), this, menu_selector(CoachChat::onSend)
        );
        send->setPosition({size.width / 2 + 145.f, 35.f});
        menu->addChild(send);

        if (auto img = portrait(c)) {
            img->setScale(70.f / std::max(img->getContentWidth(), img->getContentHeight()));
            img->setPosition({55.f, 145.f});
            m_mainLayer->addChild(img);
        }

        std::string greeting = voiceOf(c).greet;
        auto best = Mod::get()->getSavedValue<std::string>("last-best");
        if (!best.empty()) greeting += "\n\n" + best;
        auto session = Mod::get()->getSavedValue<std::string>("last-session");
        if (!session.empty()) greeting += "\n\n" + session;
        this->say(greeting);

        auto daily = CCMenuItemSpriteExtra::create(
            cleanButton("Daily", 52.f), this, menu_selector(CoachChat::onDaily)
        );
        auto levels = CCMenuItemSpriteExtra::create(
            cleanButton("Levels", 58.f), this, menu_selector(CoachChat::onLevels)
        );
        daily->setPosition({325.f, 232.f});
        levels->setPosition({382.f, 232.f});
        auto more = CCMenuItemSpriteExtra::create(
            cleanButton("Menu", 52.f), this, menu_selector(CoachChat::onMore)
        );
        more->setPosition({75.f, 232.f});
        menu->addChild(more);
        menu->addChild(daily);
        menu->addChild(levels);
        return true;
    }

    void say(std::string const& message) {
        if (m_text) m_text->removeFromParent();
        m_text = MDTextArea::create(message, {290.f, 150.f});
        m_text->setAnchorPoint({.5f, .5f});
        m_text->setPosition({255.f, 145.f});
        m_mainLayer->addChild(m_text);
    }

    void onMore(CCObject*) {
        CoachHub::create()->show();
    }

    void onDaily(CCObject*) {
        m_ai.cancel();
        this->say(dailyText());
    }

    void onLevels(CCObject*) {
        CoachWalkthrough::create(levelPages(), "Your levels")->show();
    }

    void onSend(CCObject*) {
        std::string message = m_input->getString();
        if (message.empty()) return;
        m_input->setString("");

        std::string you = "You: " + message + "\n\n";
        std::string name = currentCoach().name;
        std::string backup = coachReply(message) + chatTag();
        if (!aiOn()) {
            this->say(you + name + ": " + backup);
            return;
        }

        auto data = dataReply("what should i practice");
        auto key = lastKey();
        if (!key.empty()) {
            data += "\n" + progressText(key) + "\n" + timingText(key);
            loadKept();
            auto level = Mod::get()->getSavedValue<std::string>("name-" + key);
            for (auto it = s_clips.rbegin(); it != s_clips.rend(); ++it) {
                if (it->level != level || it->scene.empty()) continue;
                data += fmt::format("\nLatest recorded death: {}% in {}. {}", it->percent, it->mode, it->scene);
                break;
            }
        }
        auto req = aiRequest(message, data + m_log.text(), "chat");

        this->say(you + name + " is typing...");
        // m_ai belongs to this popup, so closing the chat cancels the request
        m_ai.spawn(req.post(AI_SERVER), [this, message, you, name, backup](web::WebResponse res) {
            auto json = res.json().unwrapOr(matjson::Value());
            auto reply = json["reply"].asString().unwrapOr("");
            if (!res.ok() || reply.empty()) {
                this->say(you + name + ": " + backup + fmt::format("\n\n(AI unavailable, error {})", res.code()));
                return;
            }
            auto tag = Mod::get()->getSettingValue<bool>("ai-label") ? " (AI): " : ": ";
            m_log.add(message, reply);
            this->say(you + name + tag + reply);
        });
    }

public:
    static CoachChat* create() {
        auto ret = new CoachChat();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(CoachMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        auto menu = this->getChildByID("bottom-menu");
        if (!menu) return true;
        auto button = CCMenuItemSpriteExtra::create(
            buttonArt("chat", "Chat"), this, menu_selector(CoachMenuLayer::onChat)
        );
        button->setID("chat-button"_spr);
        menu->addChild(button);
        menu->updateLayout();
        return true;
    }

    void onChat(CCObject*) {
        CoachChat::create()->show();
    }
};
