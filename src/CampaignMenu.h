#pragma once

#include "LevelJson.h"

class Game;
class Camera;
struct ImFont;

// The menu owns presentation only. Level changes and resets go through Run().
class CampaignMenu {
public:
    enum class Page { Home, Stages, Battle, Pause, Results };
    enum class Action { None, Home, Stages, Preview, Start, Resume, Retry, Next, Editor, Quit, Music, Effects, Settings, Guide };
    struct Request {
        Action action = Action::None;
        std::size_t index = 0;
        int musicPercent = -1;
    };

    CampaignMenu();
    Page Current() const { return m_page; }
    bool Visible() const { return m_page != Page::Battle; }
    bool Previewing() const { return m_page == Page::Home || m_page == Page::Stages; }
    void Open(Page page);
    void FramePreview(Camera& camera, const Game& game, float aspect) const;
    Request Draw(const Game& game, const std::vector<LevelFile>& levels,
                 const LevelFile* active, bool playtest, const char* error, bool music, bool effects,
                 int musicPercent);

private:
    ImFont* m_bold = nullptr;
    Page m_page = Page::Home;
    int m_focus = 0;
    bool m_draggingVolume = false;
};
