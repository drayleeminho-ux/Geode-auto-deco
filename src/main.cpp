#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/TextInput.hpp>
#include <random>
#include <set>
using namespace geode::prelude;

constexpr int kLayer = 99; // editor layer reserved for generated deco

struct Style { char const* name; std::vector<int> top, under, back; int channel; };
static std::vector<Style> const kStyles = {
    {"Dark Modern", {15,16}, {41},     {50,51}, 900},
    {"Minimal",     {17},    {41},     {51},    901},
    {"Industrial",  {15},    {41},     {52,60}, 902},
    {"Futuristic",  {16,17}, {41},     {50,60}, 903},
    {"Ambient",     {17},    {41},     {48,49}, 904},
    {"Abstract",    {15,17}, {41},     {50,52}, 905},
    {"Nature",      {18,19}, {41},     {48,49}, 906},
    {"Tech",        {16},    {41},     {52,60}, 907},
};

template <class T> T load(char const* k, T d) { return Mod::get()->getSavedValue<T>(k, d); }
template <class T> void save(char const* k, T v) { Mod::get()->setSavedValue<T>(k, v); }

struct Item { int id; float x, y, scale; };

static std::vector<Item> generate(LevelEditorLayer* lel) {
    CCArray* src = load<bool>("selected", false) ? lel->m_editorUI->getSelectedObjects() : lel->m_objects;
    std::vector<Item> out;
    if (!src) return out;

    auto cell = [](CCPoint p) { return std::pair<int,int>(std::floor(p.x / 30), std::floor(p.y / 30)); };
    std::set<std::pair<int,int>> solid, danger, used;
    for (auto o : CCArrayExt<GameObject*>(lel->m_objects)) {
        auto c = cell(o->getPosition());
        if (o->m_editorLayer == kLayer) used.insert(c);
        else if (o->m_objectType == GameObjectType::Solid) solid.insert(c);
        else if (o->m_objectType != GameObjectType::Decoration) danger.insert(c);
    }
    // keep 2 cells clear around hazards, orbs, pads, portals
    auto safe = [&](std::pair<int,int> c) {
        if (solid.count(c) || used.count(c)) return false;
        for (int x = -2; x <= 2; ++x)
            for (int y = -2; y <= 2; ++y)
                if (danger.count({c.first + x, c.second + y})) return false;
        return true;
    };

    auto const& st = kStyles[std::clamp<int>(load<int>("style", 0), 0, kStyles.size() - 1)];
    std::mt19937 rng(load<int>("seed", 1));
    auto roll = [&] { return (rng() % 1000) / 1000.f; };
    float density = load<double>("density", .5), random = load<double>("random", .3);
    float background = load<double>("background", .3);

    auto add = [&](std::vector<int> const& ids, std::pair<int,int> c, float chance, float scale) {
        if (roll() >= chance || !safe(c) || out.size() >= 4000) return;
        used.insert(c);
        float s = scale * (1 + (roll() - .5f) * random);
        out.push_back({ids[rng() % ids.size()], c.first * 30 + 15.f, c.second * 30 + 15.f, s});
    };
    for (auto o : CCArrayExt<GameObject*>(src)) {
        if (o->m_objectType != GameObjectType::Solid || o->m_editorLayer == kLayer) continue;
        auto c = cell(o->getPosition());
        add(st.top,   {c.first, c.second + 1}, density, .7f);
        add(st.under, {c.first, c.second - 1}, density * .7f, .8f);
        add(st.back,  {c.first, c.second + 3}, background * .3f, 1.f);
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
        for (auto const& i : m_items)
            m_ghost->drawDot({i.x, i.y}, 7 * i.scale, {.2f, .9f, 1.f, .65f});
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
            // 121 = No Touch, 24 = Z layer (behind gameplay), 20 = editor layer
            for (auto const& i : m_items)
                str += fmt::format("1,{},2,{},3,{},32,{},20,{},21,{},24,-1,121,1;",
                    i.id, i.x, i.y - 90, i.scale, kLayer, st.channel);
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
    void onStyle(CCObject* s) { save<int>("style", s->getTag()); this->rebuild(); }
    void onReset(CCObject*) {
        save<double>("density", .5); save<double>("background", .3); save<double>("random", .3);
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
            slider("Density", "density", .5, menu_selector(DecoPopup::onDensity), 188);
            slider("Background", "background", .3, menu_selector(DecoPopup::onBackground), 158);
            slider("Randomness", "random", .3, menu_selector(DecoPopup::onRandom), 128);
            toggle("Selected only", "selected", false, menu_selector(DecoPopup::onSelected), 98);
            label("Seed", 110, 66);
            auto in = TextInput::create(130, "Seed");
            in->setFilter("0123456789");
            in->setMaxCharCount(8);
            in->setString(std::to_string(load<int>("seed", 1)));
            in->setCallback([](auto const& s) { save<int>("seed", numFromString<int>(s).unwrapOr(1)); });
            put(in, 210, 66);
            button("Preview", menu_selector(DecoPopup::onPreview), 150, 25);
            button("Reset", menu_selector(DecoPopup::onReset), 270, 25);
        } else if (m_tab == 1) {
            int cur = load<int>("style", 0);
            for (int i = 0; i < static_cast<int>(kStyles.size()); ++i)
                button(kStyles[i].name, menu_selector(DecoPopup::onStyle),
                    120 + (i % 2) * 180, 185 - (i / 2) * 40, i, i == cur);
        } else if (m_tab == 2) {
            int total = m_lel->m_objects->count(), solid = 0, deco = 0;
            for (auto o : CCArrayExt<GameObject*>(m_lel->m_objects)) {
                solid += o->m_objectType == GameObjectType::Solid;
                deco += o->m_editorLayer == kLayer;
            }
            label(fmt::format("Total objects: {}", total), 210, 170);
            label(fmt::format("Solid blocks: {}", solid), 210, 135);
            label(fmt::format("Generated deco: {}", deco), 210, 100);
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
