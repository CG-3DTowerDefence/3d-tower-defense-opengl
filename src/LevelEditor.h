#pragma once

#include "Game.h"
#include "LevelJson.h"

#include <array>
#include <deque>
#include <random>

struct LevelEditorView {
    std::optional<TileCoord> hover;
    std::optional<TileCoord> portalAnchor;
    bool showRoutes = true;
    bool painting = false;
};

class LevelEditor {
public:
    enum class Refresh { None, Preview, Geometry, Full };
    enum class SaveAction { None, Save, SaveAndPlay };
    struct Actions {
        std::optional<std::size_t> load;
        bool copyActive = false;
        bool play = false;
        SaveAction save = SaveAction::None;
    };

    void Open(const Game& game, std::string_view key);
    void Close();
    void Load(LevelData level, std::string_view key);
    bool Active() const { return m_draft.has_value(); }
    const LevelData& Draft() const { return *m_draft; }
    const Game& Preview() const { return m_preview; }
    const LevelEditorView& View() const { return m_view; }
    std::string_view Filename() const { return m_filename.data(); }
    void SetFilename(std::string_view name);
    void SetMessage(std::string message, bool error);
    bool Connected() const { return m_routeSteps.has_value(); }

    Actions DrawPanel(const std::vector<LevelFile>& levels);
    void UpdatePointer(bool down, std::optional<TileCoord> hover);
    void FinishStroke();
    void Undo();
    void Redo();
    void RotatePortal();
    Refresh RefreshPreview();

private:
    enum class Brush { Terrain, Effect, Prop, Portal };
    struct PortalAnchor { TileCoord cell; Facing facing; };

    void NewBlank();
    void Record(LevelData level);
    void AddSnapshot(std::deque<LevelData>& history, LevelData level);
    void Mark(Refresh refresh);
    void UpdateRoute();
    bool Paint(TileCoord cell);
    bool PaintTerrain(TileCoord cell);
    bool PaintEffect(TileCoord cell);
    bool PaintProp(TileCoord cell);
    bool PaintPortal(TileCoord cell);
    bool ClearPortal();
    void ModelControls();
    void AtmosphereControls();

    std::optional<LevelData> m_draft;
    Game m_preview;
    LevelEditorView m_view;
    std::deque<LevelData> m_undo, m_redo;
    std::optional<LevelData> m_strokeBefore, m_uiBefore;
    std::optional<TileCoord> m_lastCell;
    std::optional<PortalAnchor> m_anchor;
    std::optional<int> m_routeSteps;
    Refresh m_refresh = Refresh::None;
    bool m_pointerDown = false;
    bool m_strokeAllowed = false;
    Brush m_brush = Brush::Terrain;
    int m_terrain = 0, m_effect = 0, m_prop = 0, m_pair = 0, m_facing = 0, m_color = 0;
    bool m_randomColor = false;
    float m_height = 0.0F;
    std::minstd_rand m_random{437};
    std::array<char, 64> m_filename{};
    std::array<char, 128> m_name{};
    std::string m_selectedKey;
    std::string m_message;
    bool m_messageError = false;
};
