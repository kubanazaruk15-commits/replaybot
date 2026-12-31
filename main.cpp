#include <Geode/Geode.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <asp/fs/std.hpp>
#include <fstream>
#include <map>

using namespace geode::prelude;

struct Input { int tick; bool down; int button; bool p1; };
enum class Mode { Off, Record, Play };

static std::vector<Input> g_inputs;
static Mode g_mode = Mode::Off;
static size_t g_next = 0;
static int g_stepTick = -1;  // tick at the start of the current physics step
static bool g_injecting = false, g_resetting = false;
static bool g_slow = false, g_freeze = false, g_step = false;

static void notify(std::string const& text) {
    Notification::create(text)->show();
}

static std::filesystem::path replayPath() {
    int id = PlayLayer::get()->m_level->m_levelID.value();
    return Mod::get()->getSaveDir().toStdPath() / (std::to_string(id) + ".rpl");
}

static void save() {
    std::ofstream file(replayPath());
    for (auto const& i : g_inputs)
        file << i.tick << ' ' << i.down << ' ' << i.button << ' ' << i.p1 << '\n';
}

static bool load() {
    std::ifstream file(replayPath());
    g_inputs.clear();
    Input i;
    while (file >> i.tick >> i.down >> i.button >> i.p1) g_inputs.push_back(i);
    return !g_inputs.empty();
}

// configDir/clicks/<pack>/ : files starting with "click" or "release"
static void playClick(bool down) {
    auto mod = Mod::get();
    if (!mod->getSettingValue<bool>("clickbot")) return;
    auto dir = mod->getConfigDir().toStdPath() / "clicks" / mod->getSettingValue<std::string>("click-pack");
    std::string prefix = down ? "click" : "release";
    std::vector<std::filesystem::path> sounds;
    auto collect = [&](std::filesystem::path const& from) {
        std::error_code error;
        for (auto const& entry : std::filesystem::directory_iterator(from, error))
            if (asp::fs::Path::fromStdPath(entry.path().filename()).string().starts_with(prefix))
                sounds.push_back(entry.path());
    };
    collect(dir);
    if (sounds.empty()) collect(mod->getResourcesDir().toStdPath());  // bundled sounds
    if (sounds.empty()) return;
    auto const& sound = sounds[std::rand() % sounds.size()];
    float volume = static_cast<float>(mod->getSettingValue<double>("click-volume"));
    FMODAudioEngine::sharedEngine()->playEffect(std::string(asp::fs::Path::fromStdPath(sound).string()), 1.f, 0.f, volume);
}

class $modify(BotGame, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (PlayLayer::get()) {
            if (g_mode == Mode::Play && !g_injecting) return;  // ignore your clicks
            if (g_mode == Mode::Record && !g_resetting) {
                int tick = g_stepTick >= 0 ? g_stepTick : m_gameState.m_currentProgress;
                g_inputs.push_back({tick, down, button, p1});
            }
        }
        if (PlayLayer::get() && !g_resetting) playClick(down);
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get()) {
            g_stepTick = m_gameState.m_currentProgress;
            while (g_mode == Mode::Play && g_next < g_inputs.size() && g_inputs[g_next].tick <= g_stepTick) {
                auto i = g_inputs[g_next++];
                g_injecting = true;
                this->handleButton(i.down, i.button, i.p1);
                g_injecting = false;
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        g_stepTick = -1;
    }

    void update(float dt) {
        if (PlayLayer::get() && g_freeze) {
            if (!g_step) return;
            g_step = false;
            dt = 1.f / 240.f;
        }
        GJBaseGameLayer::update(dt);
    }
};

class $modify(BotPlay, PlayLayer) {
    void resetLevel() {
        g_resetting = true;
        PlayLayer::resetLevel();
        g_resetting = false;

        // 0 on a fresh attempt, or the checkpoint's tick in practice mode
        int tick = m_gameState.m_currentProgress;

        if (g_mode == Mode::Record) {
            std::erase_if(g_inputs, [tick](Input const& i) { return i.tick >= tick; });
            // release anything still held at the checkpoint
            std::map<std::pair<int, bool>, bool> held;
            for (auto const& i : g_inputs) held[{i.button, i.p1}] = i.down;
            for (auto const& [key, down] : held)
                if (down) g_inputs.push_back({tick, false, key.first, key.second});
        }

        g_next = 0;
        while (g_next < g_inputs.size() && g_inputs[g_next].tick < tick) g_next++;
    }

    void levelComplete() {
        if (g_mode == Mode::Record) { save(); notify("Replay saved"); g_mode = Mode::Off; }
        PlayLayer::levelComplete();
    }

    void onQuit() {
        if (g_mode == Mode::Record && !g_inputs.empty()) save();
        g_mode = Mode::Off;
        g_freeze = g_slow = false;
        PlayLayer::onQuit();
    }
};

class $modify(CCScheduler) {
    void update(float dt) {
        if (g_slow && PlayLayer::get())
            dt *= static_cast<float>(Mod::get()->getSettingValue<double>("speed"));
        CCScheduler::update(dt);
    }
};

static void bind(std::string const& key, std::function<void()> action, bool allowRepeat = false) {
    listenForKeybindSettingPresses(key, [action, allowRepeat](Keybind const&, bool down, bool repeat, double) {
        if (down && (allowRepeat || !repeat) && PlayLayer::get()) action();
    });
}

$execute {
    std::error_code error;
    std::filesystem::create_directories(Mod::get()->getConfigDir().toStdPath() / "clicks" / "default", error);
    bind("record", [] {
        if (g_mode == Mode::Record) {
            save(); g_mode = Mode::Off; notify("Replay saved");
        } else {
            g_inputs.clear(); g_mode = Mode::Record;
            PlayLayer::get()->resetLevelFromStart();
            notify("Recording");
        }
    });
    bind("play", [] {
        if (g_mode == Mode::Play) { g_mode = Mode::Off; notify("Playback stopped"); return; }
        if (g_mode == Mode::Record) save();
        if (!load()) { g_mode = Mode::Off; notify("No replay for this level"); return; }
        g_mode = Mode::Play;
        PlayLayer::get()->resetLevelFromStart();
        notify("Playing");
    });
    bind("slow", [] { g_slow = !g_slow; notify(g_slow ? "Slow on" : "Slow off"); });
    bind("freeze", [] { g_freeze = !g_freeze; notify(g_freeze ? "Frame advance on" : "Frame advance off"); });
    bind("step", [] { g_step = true; }, true);
}
