#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/MDTextArea.hpp>
#include <Geode/ui/Notification.hpp>
#include <random>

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
    {"Zoink", "Zoink", "Hi, im Zoink. Pick me to improve your skill.", {"GD Is always fun when your good at the game.", "I Hate Geometry Dash", "Just click on the beat, it's honestly free once you learn the pattern."}},
    {"Doggie", "Doggie", "Hi, im Doggie. Pick me to improve your CPS and Skill.", {"grief", "i verified grief did you know?", "Yeah, that death hurt, take a breath. Now get back in there. You're closer than you think."}},
    {"Conix", "Conix", "Hi, im conix.", {"poop", "slaughterhouse sucks", "3 precent run on grief btw", "Bro, what was that click?! Whatever, it worked. LOCK IN, WE ARE SO BACK!"}},
    {"Denni", "Denni", "Hi, im Denni. Pick me to learn the best pre practicing skills of all time.", {"I didnt prepractice what im saying.", "Feel the sync of the song. The visual cues are telling you when to click."}},
    {"Trick", "Trick", "Hey I'm Trick, Former Top 1 Player.", {"I was out with the birds tbh", "Don't play from zero yet. Get three consistent runs from the drop first."}},
    {"Wpopoff", "Wpopoff", "Hey, I'm Wpopoff. 2nd Best Player Currently.", {"Im a menace to society, tung", "Stop hesitating! Trust your instincts and just send it!"}},
    {"Diamond", "Diamond", "Hey, I'm Diamond. I verified Sakupen Circles.", {"ooga booga, mmm steak", "Stop looking at the percentage bar. Focus on the icon and breathe."}},
    {"Cursed", "Cursed", "Hey, I'm Cursed. Verifier of the Nerfed Top 1 ILL Subsuming Vortex.", {"Lengers, ting ting ting,", "Fix the timing, don't just brute-force it."}},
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
    {"Zoink. What needs optimizing?", "Keep it simple.", "Find one click pattern that works and repeat it until it's automatic.", "New best. Just a matter of time.", "Consistency does the rest."},
    {"Hey, it's Doggie. Rough one? Tell me.", "Time to grind.", "Deaths hurt. Take a breath, then get back in there.", "NEW BEST! All that grind is paying off!", "Don't you quit on me."},
    {"BRO. What happened?! Talk to me.", "Okay okay, LOCK IN.", "Don't overthink it, we're SO back.", "NEW BEST?! WE ARE SO BACK!", "HUGE. Go go go!"},
    {"Denni here. Let's find your flow.", "Listen to the song.", "Watch the visual cues and click with the rhythm, not from memory alone.", "New best. That flowed beautifully.", "Feel the sync."},
    {"Trick here. Let's plan this properly.", "Don't play from zero yet.", "Build runs to the end, and stop before tilt sets in.", "New best. The plan is working.", "One step at a time."},
    {"wPopoff! Ready to send it?", "No hesitating.", "Trust your instincts and commit to every click.", "NEW BEST! SEND IT!", "Full send!"},
    {"Diamond. Speak.", "Focus.", "Ignore the percent. Watch the icon. Breathe.", "New best. Stay focused.", "Breathe."},
    {"Cursed. Name the exact problem.", "Be precise.", "Check your release timing. Fix it, don't brute-force it.", "New best. Still room to tighten it.", "Precision first."},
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

// One page per hard part, worst first, then general advice
static std::vector<std::string> walkthrough(GJGameLevel* level) {
    int ends[21] = {};
    int reached = 0;
    for (auto& s : load(level)) {
        for (int p : s) {
            ends[std::clamp(p / 5, 0, 20)]++;
            reached++;
        }
    }
    std::vector<std::pair<float, int>> parts;
    for (int i = 0; i < 20; i++) {
        if (reached >= 5 && ends[i] > 0) parts.push_back({static_cast<float>(ends[i]) / reached, i});
        reached -= ends[i];
    }
    std::sort(parts.rbegin(), parts.rend());
    if (parts.size() > 3) parts.resize(3);

    auto modes = loadModes(level);
    std::vector<std::string> pages;
    for (auto& [rate, i] : parts) {
        auto mode = modes[i].empty() ? std::string("unknown mode") : modes[i];
        pages.push_back(fmt::format(
            "<cr>{}-{}%</c> ({})\nYou die here {:.0f}% of the time.\n\n{}\n\n<cg>{}</c> {}",
            i * 5, i * 5 + 5, mode, rate * 100, howTo(mode),
            voiceOf(currentCoach()).drill, spot(std::max(0, i * 5 - 5), i * 5 + 5)
        ));
    }
    pages.push_back("<cy>Play better:</c>\nLearn one part at a time.\nLink parts together before full runs.\nTurn up the music and click to the beat.\nTake a short break when you start choking.\nStop on a good run, not a tilted one.");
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

class $modify(CoachPlayLayer, PlayLayer) {
    struct Fields {
        Sessions sessions;
        bool started = false;
    };

    // Only real runs: no practice, no start pos / testmode, no platformer
    bool tracking() {
        return !m_isPracticeMode && !m_isTestMode && !m_level->isPlatformer();
    }

    void record(int percent) {
        rememberLevel(m_level);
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
        if (!wasDead && player->m_isDead && tracking()) {
            int percent = std::min(this->getCurrentPercentInt(), 99);
            record(percent);
            if (percent > oldBest && oldBest > 0) {
                auto& coach = currentCoach();
                auto message = fmt::format("{}: {} {}%", coach.name, voiceOf(coach).best, percent);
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
            ButtonSprite::create("Next"), this, menu_selector(CoachWalkthrough::onNext)
        );
        next->setPosition({size.width / 2, 30.f});
        menu->addChild(next);

        this->showPage();
        return true;
    }

    void showPage() {
        if (m_text) m_text->removeFromParent();
        m_text = TextArea::create(
            m_pages[m_page], "chatFont.fnt", .7f, 250.f,
            {.5f, .5f}, 14.f, false, 0
        );
        m_text->setPosition({275.f, m_mainLayer->getContentSize().height / 2});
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
            ButtonSprite::create("Next"), this, menu_selector(CoachStats::onNext)
        );
        next->setPosition({210.f, 25.f});
        menu->addChild(next);
        auto reset = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Reset"), this, menu_selector(CoachStats::onReset)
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
        auto walk = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Walkthrough"), this, menu_selector(CoachReview::onWalk)
        );
        walk->setPosition({size.width / 2 - 60.f, 30.f});
        auto stat = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Stats"), this, menu_selector(CoachReview::onStats)
        );
        stat->setPosition({size.width / 2 + 80.f, 30.f});
        menu->addChild(stat);
        menu->addChild(walk);
        return true;
    }

    void onStats(CCObject*) {
        auto play = PlayLayer::get();
        if (play) CoachStats::create(play->m_level)->show();
    }

    void onWalk(CCObject*) {
        auto play = PlayLayer::get();
        if (!play) return;
        CoachWalkthrough::create(walkthrough(play->m_level))->show();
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
};

static std::string coachReply(std::string const& message) {
    static int last = -1;
    static std::mt19937 rng(std::random_device{}());
    auto q = " " + geode::utils::string::toLower(message) + " ";
    for (auto& ch : q) if (std::ispunct(static_cast<unsigned char>(ch))) ch = ' ';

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
    if (found < 0)
        return "Try asking about wave, duals, straight fly, memory, sightreading, spam, nerves, FPS, demons, warm ups or the editor.";
    last = found;
    auto& replies = TOPICS[found].replies;
    return replies[rng() % replies.size()];
}

class CoachChat : public Popup {
    TextInput* m_input = nullptr;
    CCNode* m_text = nullptr;

    bool init() {
        if (!Popup::init(420.f, 260.f)) return false;
        auto& c = currentCoach();
        this->setTitle(fmt::format("Chat with {}", c.name).c_str());
        auto size = m_mainLayer->getContentSize();

        m_input = TextInput::create(280.f, "Ask about a strategy", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setMaxCharCount(60);
        m_input->setPosition({size.width / 2 - 40.f, 35.f});
        m_mainLayer->addChild(m_input);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto send = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Send"), this, menu_selector(CoachChat::onSend)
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
            ButtonSprite::create("Daily"), this, menu_selector(CoachChat::onDaily)
        );
        auto levels = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Levels"), this, menu_selector(CoachChat::onLevels)
        );
        daily->getNormalImage()->setScale(.55f);
        levels->getNormalImage()->setScale(.55f);
        daily->setPosition({325.f, 232.f});
        levels->setPosition({382.f, 232.f});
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

    void onDaily(CCObject*) {
        this->say(dailyText());
    }

    void onLevels(CCObject*) {
        CoachWalkthrough::create(levelPages(), "Your levels")->show();
    }

    void onSend(CCObject*) {
        std::string message = m_input->getString();
        if (message.empty()) return;
        this->say("You: " + message + "\n\n" + currentCoach().name + ": " + coachReply(message) + " " + voiceOf(currentCoach()).chat);
        m_input->setString("");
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
