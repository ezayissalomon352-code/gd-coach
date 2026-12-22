#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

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

struct Coach { char const* id; char const* name; char const* bio; char const* line; };
static const Coach COACHES[] = {
    {"Zoink", "Zoink", "Hi, im Ace. Pick me to improve your skill.", "GD Is always fun when your good at the game.""I Hate Geometry Dash"},
    {"Doggie", "Doggie", "Hi, im Rex. Pick me to improve your CPS and Skill.", "grief""i verified grief did you know?"},
    {"Conix", "Conix", "Hi, im conix.", "poop " "slaughterhouse sucks " "3 precent run on grief btw"},
    {"Denni", "Denni", "Hi, im Denni. Pick me to learn the best pre practicing skills of all time.", "I didnt prepractice what im saying."},
};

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
            img->setScale(90.f / std::max(img->getContentWidth(), img->getContentHeight()));
            img->setPosition({65.f, size.height / 2});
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
            m_pages[m_page], "chatFont.fnt", .8f, 280.f,
            {.5f, .5f}, 17.f, false, 0
        );
        m_text->setPosition({265.f, m_mainLayer->getContentSize().height / 2});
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

class CoachReview : public Popup {
    bool init(std::string const& stats) {
        if (!Popup::init(420.f, 260.f)) return false;
        auto& c = currentCoach();
        this->setTitle(c.name);
        auto size = m_mainLayer->getContentSize();

        auto file = fmt::format("{}/{}.png", Mod::get()->getID(), c.id);
        if (auto img = CCSprite::create(file.c_str())) {
            img->setScale(90.f / std::max(img->getContentWidth(), img->getContentHeight()));
            img->setPosition({65.f, size.height / 2});
            m_mainLayer->addChild(img);
        }

        auto text = TextArea::create(
            Mod::get()->getSettingValue<bool>("show-line") ? stats + "\n\n" + c.line : stats, "chatFont.fnt", .8f, 280.f,
            {.5f, .5f}, 17.f, false, 0
        );
        text->setPosition({265.f, size.height / 2 - 10.f});
        m_mainLayer->addChild(text);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto walk = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Walkthrough"), this, menu_selector(CoachReview::onWalk)
        );
        walk->setPosition({size.width / 2, 30.f});
        menu->addChild(walk);
        return true;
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
