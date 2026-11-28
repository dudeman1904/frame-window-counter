#include "Overlay.hpp"

#include "Planner.hpp"

using namespace geode::prelude;

namespace cc {

Overlay* Overlay::create() {
    auto ret = new Overlay();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool Overlay::init() {
    if (!CCNode::init()) return false;
    this->setID("clearance-overlay"_spr);

    m_list = CCNode::create();
    this->addChild(m_list);

    m_status = CCLabelBMFont::create("", "chatFont.fnt");
    m_status->setAnchorPoint({0.f, 1.f});
    m_status->setScale(0.7f);
    m_status->setColor({255, 255, 255});
    this->addChild(m_status);
    return true;
}

void Overlay::rebuild(int listMax, float scale) {
    m_list->removeAllChildren();
    m_counts.assign(static_cast<size_t>(listMax) + 1, nullptr);
    m_listMax = listMax;

    auto win = CCDirector::get()->getWinSize();
    float rowH = 56.f * scale;
    float margin = 8.f;
    float topY = win.height - 30.f;
    float countX = margin + 100.f * scale;

    for (int row = listMax; row >= 1; --row) {
        int k = listMax - row; // 0 = top row
        float y = topY - k * rowH;
        RGB c = rowColor(row, listMax);
        ccColor3B col{c.r, c.g, c.b};

        auto name = CCLabelBMFont::create((std::to_string(row) + ":").c_str(), "bigFont.fnt");
        name->setAnchorPoint({0.f, 0.5f});
        name->setScale(scale);
        name->setColor(col);
        name->setPosition({margin, y});
        m_list->addChild(name);

        auto count = CCLabelBMFont::create("0", "bigFont.fnt");
        count->setAnchorPoint({0.f, 0.5f});
        count->setScale(scale);
        count->setColor(col);
        count->setPosition({countX, y});
        m_list->addChild(count);
        m_counts[static_cast<size_t>(row)] = count;
    }
    m_statusY = topY - listMax * rowH + rowH * 0.5f;
    m_status->setPosition({margin, m_statusY});
}

void Overlay::setCount(int row, int count) {
    if (row < 1 || row >= static_cast<int>(m_counts.size())) return;
    if (auto l = m_counts[static_cast<size_t>(row)]) l->setString(std::to_string(count).c_str());
}

void Overlay::resetCounts() {
    for (size_t i = 1; i < m_counts.size(); ++i) {
        if (m_counts[i]) m_counts[i]->setString("0");
    }
}

void Overlay::setStatus(std::string const& text) {
    m_status->setString(text.c_str());
}

void Overlay::setListVisible(bool visible) {
    m_list->setVisible(visible);
}

} // namespace cc
