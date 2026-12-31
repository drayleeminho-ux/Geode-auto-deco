#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/TextInput.hpp>
#include <random>
#include <map>
#include <set>
using namespace geode::prelude;

constexpr int kLayer = 99; // editor layer reserved for generated deco

struct Style { char const* name; int lines; float thick; int frames; float rot; bool nodes; float panel; };
static std::vector<Style> const kStyles = {
    {"Modern",      2, .07f, 2,  0, true,  1.5f}, {"Dark Modern", 3, .08f, 2,  0, false, 1.4f},
    {"Minimalist",  1, .05f, 1,  0, false, 1.2f}, {"Glow",        3, .05f, 2, 45, true,  1.1f},
    {"Industrial",  2, .14f, 2,  0, true,  1.6f}, {"Tech",        2, .05f, 3,  0, true,  1.5f},
    {"Atmospheric", 2, .10f, 1, 45, false, 1.1f}, {"Fantasy",     2, .08f, 2, 45, true,  1.0f},
    {"Abstract",    1, .10f, 3, 45, false, 1.3f},
};
static char const* const kPalettes[] = {"Level", "Cool", "Warm", "Violet", "Mono"};
static int const kHues[] = {0, -40, 140, 60, 0};
static char const* const kModes[] = {"Full", "Outlines", "Details"};

template <class T> T load(char const* k, T d) { return Mod::get()->getSavedValue<T>(k, d); }
template <class T> void save(char const* k, T v) { Mod::get()->setSavedValue<T>(k, v); }

// tone: 0 highlight, 1 mid, 2 shadow
struct Item { float x, y, sx, sy, rot; int tone; };
using Cell = std::pair<int,int>;

// Everything is placed inside existing blocks, so the player's path stays clear.
static std::vector<Item> generate(LevelEditorLayer* lel) {
    auto cell = [](CCPoint p) { return Cell(std::floor(p.x / 30), std::floor(p.y / 30)); };
    std::set<Cell> filled, blocked, decorated, scope, used;
    std::vector<std::pair<Cell, Cell>> slopes;
    bool selected = load<bool>("selected", false);

    for (auto o : CCArrayExt<GameObject*>(lel->m_objects)) {
        auto p = o->getPosition();
        auto c = cell(p);
        bool aligned = std::abs(p.x - c.first * 30 - 15) < 1 && std::abs(p.y - c.second * 30 - 15) < 1;
        // layer 99 = already generated, layer 98 = excluded by the user
        if (o->m_editorLayer == kLayer || o->m_editorLayer == 98) blocked.insert(c);
        if (o->m_objectType == GameObjectType::Solid) {
            filled.insert(c);
            if (!selected && aligned) scope.insert(c);
        }
        else if (o->m_objectType == GameObjectType::Slope) {
            filled.insert(c);
            if (aligned) slopes.push_back({c, c});
        }
        else if (o->m_objectType == GameObjectType::Decoration) decorated.insert(c);
        else blocked.insert(c);
    }
    if (selected) {
        for (auto o : CCArrayExt<GameObject*>(lel->m_editorUI->getSelectedObjects())) {
            if (o->m_objectType == GameObjectType::Solid) scope.insert(cell(o->getPosition()));
        }
    }

    // distance of every block from the nearest open space
    std::map<Cell, int> depth;
    std::vector<Cell> queue;
    for (auto c : filled) {
        bool open = false;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (c.second + y >= 0 && !filled.count({c.first + x, c.second + y})) open = true;
        if (open) { depth[c] = 0; queue.push_back(c); }
    }
    for (size_t i = 0; i < queue.size(); ++i) {
        auto c = queue[i];
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y) {
                Cell n{c.first + x, c.second + y};
                if (filled.count(n) && !depth.count(n)) { depth[n] = depth[c] + 1; queue.push_back(n); }
            }
    }
    auto deep = [&](Cell c) { auto it = depth.find(c); return it == depth.end() ? 100 : it->second; };

    auto const& st = kStyles[std::clamp<int>(load<int>("style", 0), 0, kStyles.size() - 1)];
    int seed = load<int>("seed", 1), mode = load<int>("mode", 0);
    std::mt19937 rng(seed);
    float density = load<double>("density", .5), variety = load<double>("random", .3);
    float weight = .6f + load<double>("weight", .5);
    int step = density > .66f ? 2 : density > .33f ? 3 : 4;
    std::vector<Item> out;
    auto frame = [&](float x, float y, float k, float rot) {
        for (int r = 0; r < st.frames; ++r) {
            float f = k * (1 - r * .28f);
            out.push_back({x, y, f, f, rot, r == 0 ? 1 : r == 1 ? 2 : 0});
        }
    };

    for (auto c : scope) {
        if (blocked.count(c) || out.size() > 4000) continue;
        float x = c.first * 30 + 15.f, y = c.second * 30 + 15.f;
        auto has = [&](int dx, int dy) { return filled.count({c.first + dx, c.second + dy}) > 0; };

        // continuous contour lines, mitred at outer and inner corners
        if (mode != 2 && deep(c) == 0) {
            int const sides[4][2] = {{0,1}, {0,-1}, {-1,0}, {1,0}};
            for (auto const& side : sides) {
                int nx = side[0], ny = side[1], tx = std::abs(ny), ty = std::abs(nx);
                if (has(nx, ny) || c.second + ny < 0) continue;
                for (int l = 0; l < st.lines; ++l) {
                    float d = 2.f + l * 5.f;
                    auto end = [&](int e) {
                        if (!has(tx * e, ty * e)) return 15 - d;
                        return has(tx * e + nx, ty * e + ny) ? 15 + d : 15.f;
                    };
                    float a = -end(-1), b = end(1), mid = (a + b) / 2, len = (b - a) / 30;
                    float w = st.thick * weight * (l == 2 ? 1.6f : 1.f);
                    out.push_back({x + nx * (15 - d) + tx * mid, y + ny * (15 - d) + ty * mid,
                        tx ? len : w, ty ? len : w, 0, l});
                }
            }
            if (st.nodes)
                for (int ex : {-1, 1})
                    for (int ey : {-1, 1})
                        if (!has(ex, 0) && !has(0, ey) && c.second + ey >= 0)
                            out.push_back({x + ex * 8.f, y + ey * 8.f, .16f, .16f, 45, 0});
        }
        if (mode == 1 || decorated.count(c) || used.count(c)) continue;

        // large framed panels in wide masses, small accents in thinner ones
        Cell r{c.first + 1, c.second}, u{c.first, c.second + 1}, ur{c.first + 1, c.second + 1};
        auto free = [&](Cell n) { return deep(n) >= 1 && filled.count(n) && !used.count(n)
            && !blocked.count(n) && !decorated.count(n); };
        bool gridX = (c.first + seed) % step == 0;
        if (deep(c) >= 1 && free(r) && free(u) && free(ur) && gridX && c.second % step == 0) {
            frame(x + 15, y + 15, st.panel, st.rot);
            used.insert({r, u, ur});
        }
        else if (deep(c) == 1 && gridX && c.second % 2 == 0 && (rng() % 100) / 100.f >= variety * .5f) {
            frame(x, y, .45f, (c.first / step) % 2 ? 45.f : st.rot);
        }
    }
    // a matching line along 45 degree slopes
    if (mode != 2 && !selected)
        for (auto const& sl : slopes) {
            auto c = sl.first;
            auto has = [&](int dx, int dy) { return filled.count({c.first + dx, c.second + dy}) > 0; };
            int sx = has(1, 0) && !has(-1, 0) ? 1 : has(-1, 0) && !has(1, 0) ? -1 : 0;
            int sy = has(0, -1) && !has(0, 1) ? -1 : has(0, 1) && !has(0, -1) ? 1 : 0;
            if (!sx || !sy || blocked.count(c)) continue;
            out.push_back({c.first * 30 + 15.f + sx * 3.f, c.second * 30 + 15.f + sy * 3.f,
                1.2f, st.thick * weight, sx * sy < 0 ? -45.f : 45.f, 0});
        }
    return out;
}

class PreviewBar : public CCMenu {
    Ref<LevelEditorLayer> m_lel;
    Ref<CCDrawNode> m_ghost;
    std::vector<Item> m_items;

    void draw_() {
        m_items = generate(m_lel);
        m_ghost->clear();
        for (auto const& i : m_items) {
            float r = -i.rot * 3.14159265f / 180, cs = std::cos(r), sn = std::sin(r);
            CCPoint v[4];
            float const q[4][2] = {{-15,-15}, {15,-15}, {15,15}, {-15,15}};
            for (int n = 0; n < 4; ++n) {
                float px = q[n][0] * i.sx, py = q[n][1] * i.sy;
                                v[n] = CCPoint(i.x + px * cs - py * sn, i.y + px * sn + py * cs);
            }
            m_ghost->drawPolygon(v, 4, {0, 0, 0, 0}, .5f, i.tone == 0 ? ccColor4F{1, 1, 1, 1} : i.tone == 1 ? ccColor4F{.3f, .85f, 1, 1} : ccColor4F{.1f, .2f, .5f, 1});
        }
        Notification::create(fmt::format("{} decorations proposed", m_items.size()))->show();
    }
    void onCompare(CCObject*) { m_ghost->setVisible(!m_ghost->isVisible()); }
    void onRegen(CCObject*) { save<int>("seed", load<int>("seed", 1) + 1); draw_(); }
    void onCancel(CCObject*) { this->close(); }
    void onApply(CCObject*) {
        if (!load<bool>("confirm", true)) return this->commit();
        createQuickPopup("Apply", fmt::format("Add {} objects to layer {}?", m_items.size(), kLayer),
            "Cancel", "Apply", [self = Ref(this)](auto, bool yes) { if (yes) self->commit(); });
    }
    void commit() {
        if (!m_items.empty()) {
            auto const& st = kStyles[std::clamp<int>(load<int>("style", 0), 0, kStyles.size() - 1)];
            std::string str;
            // Colors use built-in channels (1007 light BG, 1011 white) plus per-object HSV,
            // so none of the level's own color channels are changed.
            int pal = std::clamp<int>(load<int>("palette", 0), 0, 4);
            float shade = 1.f - .7f * load<double>("shade", .6);
            for (auto const& i : m_items) {
                int channel = i.tone == 0 || pal == 4 ? 1011 : 1007;
                float value = i.tone == 0 ? 1.f : i.tone == 1 ? .85f : shade;
                str += fmt::format("1,1,2,{},3,{},128,{},129,{},6,{},20,{},21,{},41,1,43,{}a1a{}a0a0,24,5,25,{},121,1;",
                    i.x, i.y - 90, i.sx, i.sy, i.rot, kLayer, channel, kHues[pal], value, 3 - i.tone);
            }
            m_lel->createObjectsFromString(str, false, false);
            Notification::create("Applied", NotificationIcon::Success)->show();
        }
        this->close();
    }
    void close() {
        m_ghost->removeFromParent();
        this->removeFromParent();
    }
public:
    static void open(LevelEditorLayer* lel) {
        auto ui = lel->m_editorUI;
        if (ui->getChildByID("preview-bar"_spr)) return;
        auto bar = new PreviewBar();
        bar->init();
        bar->autorelease();
        bar->setID("preview-bar"_spr);
        bar->m_lel = lel;
        bar->m_ghost = CCDrawNode::create();
        lel->m_objectLayer->addChild(bar->m_ghost, 1000);
        auto btn = [&](char const* text, SEL_MenuHandler fn, float x) {
            auto s = ButtonSprite::create(text);
            s->setScale(.55f);
            auto b = CCMenuItemSpriteExtra::create(s, bar, fn);
            b->setPositionX(x);
            bar->addChild(b);
        };
        btn("Compare", menu_selector(PreviewBar::onCompare), -120);
        btn("Regen",   menu_selector(PreviewBar::onRegen),   -40);
        btn("Apply",   menu_selector(PreviewBar::onApply),    40);
        btn("Cancel",  menu_selector(PreviewBar::onCancel),  120);
        auto win = CCDirector::get()->getWinSize();
        bar->setPosition({win.width / 2, win.height - 55});
        ui->addChild(bar, 100);
        bar->draw_();
    }
};

class DecoPopup : public Popup {
    LevelEditorLayer* m_lel = nullptr;
    std::vector<CCNode*> m_body;
    int m_tab = 0;

    void put(CCNode* n, float x, float y, bool inMenu = false) {
        n->setPosition({x, y});
        (inMenu ? static_cast<CCNode*>(m_buttonMenu) : m_mainLayer)->addChild(n);
        m_body.push_back(n);
    }
    void label(std::string const& t, float x, float y, float s = .4f) {
        auto l = CCLabelBMFont::create(t.c_str(), "bigFont.fnt");
        l->setScale(s);
        put(l, x, y);
    }
    CCMenuItemSpriteExtra* button(char const* t, SEL_MenuHandler fn, float x, float y,
                                  int tag = 0, bool on = false) {
        auto s = ButtonSprite::create(t, "bigFont.fnt", on ? "GJ_button_02.png" : "GJ_button_04.png");
        s->setScale(.5f);
        auto b = CCMenuItemSpriteExtra::create(s, this, fn);
        b->setTag(tag);
        put(b, x, y, true);
        return b;
    }
    void slider(char const* name, char const* key, double def, SEL_MenuHandler fn, float y) {
        label(name, 90, y);
        auto s = Slider::create(this, fn, .7f);
        s->setValue(load<double>(key, def));
        put(s, 270, y);
    }
    void toggle(char const* name, char const* key, bool def, SEL_MenuHandler fn, float y) {
        label(name, 160, y);
        auto t = CCMenuItemToggler::createWithStandardSprites(this, fn, .6f);
        t->toggle(load<bool>(key, def));
        put(t, 300, y, true);
    }
    static void saveSlider(char const* k, CCObject* s) {
        save<double>(k, static_cast<SliderThumb*>(s)->getValue());
    }
    void onDensity(CCObject* s) { saveSlider("density", s); }
    void onBackground(CCObject* s) { saveSlider("background", s); }
    void onRandom(CCObject* s) { saveSlider("random", s); }
    void onSelected(CCObject* s) { save<bool>("selected", !static_cast<CCMenuItemToggler*>(s)->isToggled()); }
    void onConfirm(CCObject* s) { save<bool>("confirm", !static_cast<CCMenuItemToggler*>(s)->isToggled()); }
    void onTab(CCObject* s) { m_tab = s->getTag(); this->rebuild(); }
    void onShade(CCObject* s) { saveSlider("shade", s); }
    void onWeight(CCObject* s) { saveSlider("weight", s); }
    void onMode(CCObject*) { save<int>("mode", (load<int>("mode", 0) + 1) % 3); this->rebuild(); }
    void onPalette(CCObject*) { save<int>("palette", (load<int>("palette", 0) + 1) % 5); this->rebuild(); }
    void onShuffle(CCObject*) {
        std::mt19937 r(std::random_device{}());
        save<int>("seed", r() % 100000); save<int>("style", r() % kStyles.size()); save<int>("palette", r() % 5);
        this->rebuild();
    }
    void onRemove(CCObject*) {
        createQuickPopup("Remove", fmt::format("Delete everything on editor layer {}?", kLayer), "Cancel", "Delete",
            [self = Ref(this)](auto, bool yes) {
                if (!yes) return;
                auto ui = self->m_lel->m_editorUI;
                auto list = CCArray::create();
                for (auto o : CCArrayExt<GameObject*>(self->m_lel->m_objects))
                    if (o->m_editorLayer == kLayer) list->addObject(o);
                if (list->count()) {
                    ui->deselectAll();
                    ui->selectObjects(list, true);
                    ui->onDeleteSelected(nullptr);
                }
                self->rebuild();
            });
    }
    void onStyle(CCObject* s) { save<int>("style", s->getTag()); this->rebuild(); }
    void onReset(CCObject*) {
        save<double>("density", .5); save<double>("background", .3); save<double>("random", .3); save<double>("weight", .5); save<double>("shade", .6);
        save<int>("mode", 0); save<int>("palette", 0);
        save<int>("seed", 1); save<bool>("selected", false);
        this->rebuild();
    }
    void onPreview(CCObject*) {
        auto lel = m_lel;
        if (load<bool>("selected", false) && lel->m_editorUI->getSelectedObjects()->count() == 0) {
            Notification::create("Select some blocks first", NotificationIcon::Error)->show();
            return;
        }
        this->onClose(nullptr);
        PreviewBar::open(lel);
    }
    void rebuild() {
        for (auto n : m_body) n->removeFromParent();
        m_body.clear();
        char const* tabs[] = {"Decorate", "Styles", "Utilities", "Settings"};
        for (int i = 0; i < 4; ++i)
            button(tabs[i], menu_selector(DecoPopup::onTab), 60 + i * 100, 225, i, i == m_tab);
        if (m_tab == 0) {
            slider("Accents", "density", .5, menu_selector(DecoPopup::onDensity), 192);
            slider("Line weight", "weight", .5, menu_selector(DecoPopup::onWeight), 167);
            slider("Shading", "shade", .6, menu_selector(DecoPopup::onShade), 142);
            slider("Variety", "random", .3, menu_selector(DecoPopup::onRandom), 117);
            button(fmt::format("Mode: {}", kModes[load<int>("mode", 0) % 3]).c_str(),
                menu_selector(DecoPopup::onMode), 120, 88);
            button(fmt::format("Colors: {}", kPalettes[load<int>("palette", 0) % 5]).c_str(),
                menu_selector(DecoPopup::onPalette), 300, 88);
            label("Selected only", 80, 58);
            auto sel = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(DecoPopup::onSelected), .6f);
            sel->toggle(load<bool>("selected", false));
            put(sel, 160, 58, true);
            label("Seed", 235, 58);
            auto in = TextInput::create(110, "Seed");
            in->setFilter("0123456789");
            in->setMaxCharCount(8);
            in->setString(std::to_string(load<int>("seed", 1)));
            in->setCallback([](auto const& s) { save<int>("seed", numFromString<int>(s).unwrapOr(1)); });
            put(in, 320, 58);
            button("Preview", menu_selector(DecoPopup::onPreview), 90, 22);
            button("Shuffle", menu_selector(DecoPopup::onShuffle), 210, 22);
            button("Reset", menu_selector(DecoPopup::onReset), 330, 22);
        } else if (m_tab == 1) {
            int cur = load<int>("style", 0);
            for (int i = 0; i < static_cast<int>(kStyles.size()); ++i)
                button(kStyles[i].name, menu_selector(DecoPopup::onStyle),
                    80 + (i % 3) * 130, 180 - (i / 3) * 45, i, i == cur);
        } else if (m_tab == 2) {
            int total = m_lel->m_objects->count(), solid = 0, deco = 0;
            for (auto o : CCArrayExt<GameObject*>(m_lel->m_objects)) {
                solid += o->m_objectType == GameObjectType::Solid;
                deco += o->m_editorLayer == kLayer;
            }
            label(fmt::format("Total objects: {}", total), 210, 170);
            label(fmt::format("Solid blocks: {}", solid), 210, 135);
            label(fmt::format("Generated deco: {}", deco), 210, 100);
            button("Remove generated", menu_selector(DecoPopup::onRemove), 210, 55);
        } else {
            toggle("Confirm apply", "confirm", true, menu_selector(DecoPopup::onConfirm), 150);
        }
        handleTouchPriority(this);
    }
    bool init(LevelEditorLayer* lel) {
        if (!Popup::init(420, 270)) return false;
        m_lel = lel;
        this->setTitle("Auto Decorator");
        this->rebuild();
        return true;
    }
public:
    static DecoPopup* create(LevelEditorLayer* lel) {
        auto p = new DecoPopup();
        if (p->init(lel)) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
};

class $modify(DecoEditorUI, EditorUI) {
    bool init(LevelEditorLayer* lel) {
        if (!EditorUI::init(lel)) return false;
        auto s = ButtonSprite::create("Deco");
        s->setScale(.55f);
        auto b = CCMenuItemSpriteExtra::create(s, this, menu_selector(DecoEditorUI::onDeco));
        auto menu = CCMenu::createWithItem(b);
        auto win = CCDirector::get()->getWinSize();
        menu->setPosition({95, win.height - 55});
        menu->setID("open-menu"_spr);
        this->addChild(menu, 100);
        return true;
    }
    void onDeco(CCObject*) {
        if (auto p = DecoPopup::create(m_editorLayer)) p->show();
    }
};
