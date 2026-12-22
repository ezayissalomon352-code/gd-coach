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
    if (total < 20) {
        return fmt::format("Only {} runs so far. Play at least 20 from 0% so I can spot a pattern.", total);
    }

    // death rate = deaths in a section / runs that reached it
    int reached = total;
    int worst = -1, late = -1;
    float worstRate = 0.f, lateRate = 0.f;
    for (int i = 0; i < 20; i++) {
        if (reached >= 5) {
            float rate = static_cast<float>(ends[i]) / reached;
            if (rate > worstRate) { worstRate = rate; worst = i; }
            if (i >= 12 && rate > lateRate) { lateRate = rate; late = i; }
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
        PlayLayer::destroyPlayer(player, object);
        if (!wasDead && player->m_isDead && tracking()) {
            record(std::min(this->getCurrentPercentInt(), 99));
        }
    }

    void levelComplete() {
        if (tracking()) record(100);
        PlayLayer::levelComplete();
    }
};

struct Coach { char const* id; char const* name; char const* bio; char const* line; };
static const Coach COACHES[] = {
    {"ace", "Ace", "Hi, im Ace. Pick me to improve your skill.", "GD Is always fun when your good at the game."},
    {"rex", "Rex", "Hi, im Rex. Pick me to improve your CPS and Skill.", "grief"},
    {"conix", "Conix", "Hi, im conix.", "poop"},
    {"denni", "Denni", "Hi, im Denni. Pick me to learn the best pre practicing skills of all time.", "I didnt prepractice what im saying."},
};

static Coach const& currentCoach() {
    auto id = Mod::get()->getSavedValue<std::string>("coach", "ace");
    for (auto& c : COACHES) if (id == c.id) return c;
    return COACHES[0];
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

class $modify(CoachPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // our own menu, so other mods' layouts can't hide the button
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Coach"), this,
            menu_selector(CoachPauseLayer::onCoach)
        );
        button->setID("coach-button"_spr);

        auto menu = CCMenu::create();
        menu->setID("coach-menu"_spr);
        menu->setPosition({CCDirector::get()->getWinSize().width - 55.f, 35.f});
        menu->addChild(button);
        this->addChild(menu, 10);

        auto pick = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Coaches"), this,
            menu_selector(CoachPauseLayer::onPicker)
        );
        pick->setPosition({-90.f, 0.f});
        menu->addChild(pick);
    }

    void onCoach(CCObject*) {
        auto play = PlayLayer::get();
        if (!play) return;
        auto& c = currentCoach();
        auto text = report(play->m_level) + "\n\n" + c.line;
        FLAlertLayer::create(nullptr, c.name, text, "OK", nullptr, 380.f)->show();
    }

    void onPicker(CCObject*) {
        CoachPicker::create()->show();
    }
};
