#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/TextInput.hpp>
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
            "<cr>Hardest spot:</c> {}-{}% (you die there {:.0f}% of the times you reach it)\n",
            worst * 5, worst * 5 + 5, worstRate * 100
        );
        out += fmt::format(
            "<cg>Practice:</c> put a start pos at {}% and aim to pass {}% five times in a row.\n",
            std::max(0, worst * 5 - 5), worst * 5 + 5
        );
    }
    if (late >= 0) {
        out += fmt::format(
            "<cy>Choke zone:</c> {}-{}% ({:.0f}% death rate). Do runs from 50% to the end.",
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
    std::string tip = "Watch the spot in practice mode and click to the music.";
    if (mode.ends_with("cube")) tip = "Learn where each click goes. Hold only when the jumps repeat.";
    if (mode.ends_with("ship")) tip = "Use short, even taps to stay level. Look ahead, not at your icon.";
    if (mode.ends_with("ufo")) tip = "Each click is one hop. Find a steady rhythm and click a bit early.";
    if (mode.ends_with("ball")) tip = "Click once per gravity switch. Count the clicks out loud.";
    if (mode.ends_with("wave")) tip = "Make small, quick clicks and aim for the middle of the gap.";
    if (mode.ends_with("robot")) tip = "Hold length sets jump height. Practice short and long holds.";
    if (mode.ends_with("spider")) tip = "The teleport is instant, so memorize the order of clicks.";
    if (mode.ends_with("swing")) tip = "Click to flip early, because it takes a moment to turn around.";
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
            "<cr>{}-{}%</c> ({})\nYou die here {:.0f}% of the time.\n\n{}\n\n<cg>Drill:</c> start pos at {}%, pass it 5 times in a row.",
            i * 5, i * 5 + 5, mode, rate * 100, howTo(mode), std::max(0, i * 5 - 5)
        ));
    }
    pages.push_back("<cy>Play better:</c>\nLearn one part at a time.\nLink parts together before full runs.\nTurn up the music and click to the beat.\nTake a break when you start choking.");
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
        PlayLayer::destroyPlayer(player, object);
        if (!wasDead && player->m_isDead && tracking()) {
            int percent = std::min(this->getCurrentPercentInt(), 99);
            record(percent);
            auto modes = loadModes(m_level);
            modes[std::clamp(percent / 5, 0, 19)] = mode;
            Mod::get()->setSavedValue("modes-" + levelKey(m_level), modes);
        }
    }

    void levelComplete() {
        if (tracking()) record(100);
        PlayLayer::levelComplete();
    }
};

struct Coach { char const* id; char const* name; char const* bio; std::vector<char const*> lines; };
static const Coach COACHES[] = {
    {"Zoink", "Zoink", "Hi, im Ace. Pick me to improve your skill.", {"GD Is always fun when your good at the game.", "I Hate Geometry Dash"}},
    {"Doggie", "Doggie", "Hi, im Rex. Pick me to improve your CPS and Skill.", {"grief", "i verified grief did you know?"}},
    {"Conix", "Conix", "Hi, im conix.", {"poop", "slaughterhouse sucks", "3 precent run on grief btw"}},
    {"Denni", "Denni", "Hi, im Denni. Pick me to learn the best pre practicing skills of all time.", {"I didnt prepractice what im saying."}},
};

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

    bool init() {
        if (!Popup::init(380.f, 230.f)) return false;
        this->setTitle("Pick your coach");

        auto center = m_mainLayer->getContentSize() / 2;
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);

        for (int i = 0; i < 4; i++) {
            auto file = fmt::format("{}/{}.png", Mod::get()->getID(), COACHES[i].id);
            auto img = CCSprite::create(file.c_str());
            if (!img) continue;
            img->setScale(70.f / img->getContentWidth());
            auto button = CCMenuItemSpriteExtra::create(img, this, menu_selector(CoachPicker::onPick));
            button->setTag(i);
            button->setPosition({center.width + (i - 1.5f) * 85.f, center.height + 15.f});
            menu->addChild(button);
        }

        m_info = CCLabelBMFont::create("", "chatFont.fnt", 340.f, kCCTextAlignmentCenter);
        m_info->setPosition({center.width, 45.f});
        m_mainLayer->addChild(m_info);
        this->showSelected();
        return true;
    }

    void showSelected() {
        auto& c = currentCoach();
        m_info->setString(fmt::format("{}\n{}", c.name, c.bio).c_str());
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

    bool init(std::vector<std::string> pages) {
        if (!Popup::init(420.f, 260.f)) return false;
        m_pages = std::move(pages);
        auto& c = currentCoach();
        this->setTitle(fmt::format("{}'s walkthrough", c.name).c_str());
        auto size = m_mainLayer->getContentSize();

        auto file = fmt::format("{}/{}.png", Mod::get()->getID(), c.id);
        if (auto img = CCSprite::create(file.c_str())) {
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
            {.5f, .5f}, 17.f, false, 0
        );
        m_text->setPosition({275.f, m_mainLayer->getContentSize().height / 2});
        m_mainLayer->addChild(m_text);
    }

    void onNext(CCObject*) {
        m_page = (m_page + 1) % m_pages.size();
        this->showPage();
    }

public:
    static CoachWalkthrough* create(std::vector<std::string> pages) {
        auto ret = new CoachWalkthrough();
        if (ret->init(std::move(pages))) {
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
                plan = fmt::format("1. Drill {}% to {}% until you pass 5 in a row.\n2. Link {}% to {}%.\n",
                    from, to, std::max(0, worst * 5 - 20), std::min(100, to + 5));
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
            auto text = TextArea::create(plan, "chatFont.fnt", .65f, 360.f, {.5f, .5f}, 14.f, false, 0);
            text->setPosition({210.f, 120.f});
            m_view->addChild(text);
        }
    }

    void onNext(CCObject*) {
        m_tab = (m_tab + 1) % 3;
        this->draw();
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

        auto file = fmt::format("{}/{}.png", Mod::get()->getID(), c.id);
        if (auto img = CCSprite::create(file.c_str())) {
            img->setScale(80.f / std::max(img->getContentWidth(), img->getContentHeight()));
            img->setPosition({55.f, size.height / 2});
            m_mainLayer->addChild(img);
        }

        auto text = TextArea::create(
            Mod::get()->getSettingValue<bool>("show-line") ? stats + "\n\n" + randomLine(c) : stats, "chatFont.fnt", .7f, 250.f,
            {.5f, .5f}, 17.f, false, 0
        );
        text->setPosition({275.f, size.height / 2 - 10.f});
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

// Offline replies picked by keyword
static std::string coachReply(std::string const& message) {
    auto q = geode::utils::string::toLower(message);
    auto has = [&](char const* word) { return q.find(word) != std::string::npos; };

    for (auto mode : {"cube", "ship", "ufo", "ball", "wave", "robot", "spider", "swing"}) {
        if (has(mode)) return howTo(mode);
    }
    if (has("chok") || has("nerv") || has("shak"))
        return "Do runs from the middle to the end until the ending feels boring. Breathe out before the hard part.";
    if (has("practice") || has("start pos") || has("startpos"))
        return "Split the level into small parts. Pass each one 5 times in a row, then link them together.";
    if (has("timing") || has("click") || has("sync"))
        return "Turn the music up and match your clicks to the beat. Say the rhythm out loud.";
    if (has("stuck") || has("hard") || has("die"))
        return "Put a start pos just before where you die and drill only that part. Then add the part before it.";
    if (has("tired") || has("tilt") || has("mad") || has("rage"))
        return "Take a 10 minute break. Playing tilted builds bad habits.";
    return "Ask me about a game mode (like wave or ship), choking, practice, timing, or a part you're stuck on.";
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

        this->say("What do you want to work on?");
        return true;
    }

    void say(std::string const& message) {
        if (m_text) m_text->removeFromParent();
        m_text = TextArea::create(message, "chatFont.fnt", .8f, 360.f, {.5f, .5f}, 17.f, false, 0);
        m_text->setPosition({m_mainLayer->getContentSize().width / 2, 145.f});
        m_mainLayer->addChild(m_text);
    }

    void onSend(CCObject*) {
        std::string message = m_input->getString();
        if (message.empty()) return;
        this->say("You: " + message + "\n\n" + currentCoach().name + ": " + coachReply(message));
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
            buttonArt("select", "Chat"), this, menu_selector(CoachMenuLayer::onChat)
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
