#pragma once
#include <Geode/Geode.hpp>

#include <string>
#include <vector>

namespace cc {

// Top-left list:   7: 0
//                  6: 0   ...   1: 0
// Each row is coloured per clearance total; counts tick up live during playback.
class Overlay : public cocos2d::CCNode {
public:
    static Overlay* create();

    void rebuild(int listMax, float scale);
    void setCount(int row, int count);
    void resetCounts();
    void setStatus(std::string const& text);
    void setListVisible(bool visible);

protected:
    bool init() override;

    int m_listMax = 0;
    cocos2d::CCNode* m_list = nullptr;
    std::vector<cocos2d::CCLabelBMFont*> m_counts; // index = row (1..listMax)
    cocos2d::CCLabelBMFont* m_status = nullptr;
    float m_statusY = 0.f;
};

} // namespace cc
