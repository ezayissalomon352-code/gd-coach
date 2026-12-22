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

class $modify(CoachPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto menu = this->getChildByID("left-button-menu");
        if (!menu) return;

        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Coach"), this,
            menu_selector(CoachPauseLayer::onCoach)
        );
        button->setID("coach-button"_spr);
        menu->addChild(button);
        menu->updateLayout();
    }

    void onCoach(CCObject*) {
        auto play = PlayLayer::get();
        if (!play) return;
        FLAlertLayer::create(
            nullptr, "GD Coach", report(play->m_level), "OK", nullptr, 380.f
        )->show();
    }
};
