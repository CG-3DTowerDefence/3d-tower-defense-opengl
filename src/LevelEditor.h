#pragma once

#include "Game.h"
#include "LevelJson.h"

#include <array>
#include <deque>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

struct LevelEditorView {
    std::optional<TileCoord> hover;
    std::optional<TileCoord> portalAnchor;
    std::optional<Facing> portalAnchorFacing;
    bool portalBrushActive = false;
    Facing portalPreviewFacing = Facing::North;
    glm::vec3 portalPreviewColor{0.14F, 0.88F, 1.0F};
    bool showRoutes = true;
    bool painting = false;
    bool selectMode = true;
    std::optional<TileCoord> obstacleCell, unloadCell;
    bool pickingCell = false;
    bool validPick = false;
    bool pickingWaypoints = false;
    bool pickingAirdrop = false;
    bool previewFlying = false;
    std::optional<TileCoord> previewOrigin;
    std::optional<TileCoord> previewAirdropCell;
    std::optional<TileCoord> previewGoal;
    std::vector<PathWaypoint> previewWaypoints;
    std::vector<TileCoord> selectedCells;
    std::vector<TileCoord> pastePreviewCells;
    // Wave-track single-group 3D route highlight (empty = no highlight).
    int highlightWave = -1;
    int highlightGroup = -1;
    std::vector<PathWaypoint> highlightPath;
    bool routeDimmed = false;
    // Gate marker placement preview (0 ground, 1 air, 2 goal).
    int gatePreviewMarker = -1;
    std::optional<TileCoord> gatePreviewCell;
};

class LevelEditor {
public:
    explicit LevelEditor(Game::TowerRuleset ruleset = Game::TowerRuleset::Legacy5) {
        m_preview.SetTowerRuleset(ruleset);
    }

    enum class Refresh { None, Preview, Geometry, Full };
    enum class SaveAction { None, Save, SaveAndPlay };
    enum class Category { Select = 0, Terrain = 1, Marker = 2, Portal = 3, Prop = 4, Wave = 5, Settings = 6 };

    struct RenameRequest {
        std::filesystem::path oldPath;
        std::string newKey;
        std::string newDisplayName;
    };

    struct Actions {
        std::optional<std::size_t> load;
        bool copyActive = false;
        bool play = false;
        bool exitToGame = false;
        bool restoreAutosave = false;
        bool dismissAutosave = false;
        SaveAction save = SaveAction::None;
        std::optional<std::size_t> loadAfterSave;
        bool exitAfterSave = false;
        std::optional<RenameRequest> rename;
        std::optional<std::filesystem::path> deletePath;
    };

    void Open(const Game& game, std::string_view key, bool readOnly);
    void Close();
    bool Load(LevelData level, std::string_view key, bool readOnly, bool keepDirty = false);
    bool Active() const { return m_draft.has_value(); }
    const LevelData& Draft() const { return *m_draft; }
    const Game& Preview() const { return m_preview; }
    const LevelEditorView& View() const { return m_view; }
    std::string_view Filename() const { return m_filename.data(); }
    std::string_view SelectedKey() const { return m_selectedKey; }
    bool IsDirty() const { return m_dirty; }
    bool IsReadOnly() const { return m_isReadOnly; }
    enum class RouteStatus { Ready, MissingBoth, MissingSpawn, MissingGoal, Disconnected };
    RouteStatus GetRouteStatus() const { return m_routeStatus; }
    bool Connected() const { return !m_previewInvalid && m_routeStatus == RouteStatus::Ready; }
    float LeftDrawerWidth() const { return m_leftDrawerWidth; }
    // Bottom UI footprint used by the 3D XYZ gizmo to avoid the new bottom bar.
    float EditorGizmoBottomInset() const;
    int ActiveCategory() const { return static_cast<int>(m_category); }

    // F3 category bar + top-level editing shortcuts.
    bool HandleCategoryKey(int oneBasedIndex);
    void SelectCategory(int oneBasedIndex);
    bool HandleHeightNudge(int direction);
    bool HandleEyedropper(std::optional<TileCoord> cell);

    void SetFilename(std::string_view name);
    void SetMessage(std::string message, bool error);
    void ShowToast(std::string text, bool error = false, float duration = 3.0F);
    void Tick(float deltaSeconds);
    bool ShouldAutosave();
    void ResetAutosaveTimer();
    const char* ToastText() const { return m_toastTime > 0.0F ? m_toastText.c_str() : nullptr; }
    float ToastOpacity() const { return m_toastTime > 0.0F ? std::min(1.0F, m_toastTime) : 0.0F; }
    bool ToastIsError() const { return m_toastError; }

    void MarkSaved(std::string_view key, std::string_view displayName);

    // Unity-style lossless playtest snapshot loop.
    bool HasPlaytestStash() const { return m_playtestStash.has_value(); }
    bool IsPlaytestStashDirty() const { return m_playtestStash && m_playtestStash->dirty; }
    bool StashForPlaytest(Game& game);
    void ReportSaveError(std::string message, bool autosave);
    void ClearSizeError() { m_sizeError.clear(); }
    bool RestoreFromPlaytest();
    void DiscardPlaytestStash() { m_playtestStash.reset(); }

    // Guarded transitions (intercepted with unsaved modal when m_dirty == true).
    void RequestSwitchLevel(std::size_t index);
    void RequestExit();
    void RequestQuickSave();
    void RequestNewLevelModal(bool copyCurrent);

    Actions DrawPanel(const std::vector<LevelFile>& levels, bool hasAutosave);
    void UpdatePointer(bool down, std::optional<TileCoord> hover, bool shift = false);
    bool HandleRightClick();
    bool HandleEscape();
    bool HandleRotateKey();
    bool CopySelection();
    bool PasteClipboard();
    bool MirrorSelection(bool horizontal);
    bool DeleteSelectedObjects();
    bool DeleteSelectedTerrainToVoid();
    void FinishStroke();
    enum class Pick { None, Waypoint, Airdrop, Obstacle, Unload };
    void StartPick(Pick mode, int wave, int group = -1);
    void ResizeMap(int newCols, int newRows, bool blank);
    void SelectRockBrush(int maxHp = 6);
    void AppendTemplate(EnemyTemplate value, bool copy = false);
    std::size_t UndoDepth() const { return m_undo.size(); }
    std::size_t RedoDepth() const { return m_redo.size(); }
    void Undo();
    void Redo();
    void RotatePortal();
    Refresh RefreshPreview();

private:
    enum class ToolMode { Select, Paint };
    enum class Brush { Terrain, Marker, Effect, Prop, Portal };
    enum class PendingKind { None, LoadIndex, NewModal, ForkBuiltin, ExitEditor };

    struct PortalAnchor {
        TileCoord cell;
        Facing facing;
    };

    struct ClipboardCell {
        bool occupied = false;
        Tile tile{};
        int rockHp = 0;
        bool hasPillar = false;
        float pillarYaw = 0.0F;
        bool hasResonance = false;
        bool hasAirSpawn = false;
        bool hasGroundSpawn = false;
        bool hasGoal = false;
        std::vector<FungiPropSpec> fungi;
        std::vector<ScenePropSpec> sceneProps;
        std::vector<SurfaceDecalSpec> surfaceDecals;
    };

    struct ClipboardRegion {
        int width = 0;
        int height = 0;
        int rotationSteps = 0; // 0..3 (90 deg CW per step)
        std::vector<ClipboardCell> cells;
        bool Empty() const { return width <= 0 || height <= 0 || cells.empty(); }
    };

    struct WorkspaceSnapshot {
        LevelData draft;
        std::deque<LevelData> undo;
        std::deque<LevelData> redo;
        std::string selectedKey;
        std::string filename;
        std::string displayName;
        bool dirty = false;
        bool readOnly = false;
        int editCols = 16;
        int editRows = 8;
    };

    bool NewBlank(int cols, int rows, std::string_view displayName, std::string_view key, bool markDirty);
    void Record(LevelData level);
    void AddSnapshot(std::deque<LevelData>& history, LevelData level);
    void Mark(Refresh refresh);
    void MarkDirty();
    void SyncSpawnAndGoalLists();
    void SyncSelectionView();
    void UpdatePastePreview();
    void UpdateRoute();
    void UpdatePathPreview();
    bool Paint(TileCoord cell);
    bool PaintTerrain(TileCoord cell);
    bool SetTerrain(TileCoord cell, TileKind kind, float height);
    bool PaintMarker(TileCoord cell);
    bool PaintEffect(TileCoord cell);
    bool PaintProp(TileCoord cell);
    bool PaintPortal(TileCoord cell);
    bool ClearPortal();

    void DrawTopToolbar(Actions& actions, float& topBarBottom);
    void DrawLibraryDrawer(const std::vector<LevelFile>& levels, bool hasAutosave, float topY, Actions& actions);
    void DrawBottomBar(float& bottomBarTop);
    void DrawSubPanel(float bottomY);
    void DrawWaveTrackPanel(float bottomY);
    void DrawSelectionCard(float bottomY);
    void DrawMonsterPicker();
    float SubPanelHeight() const;
    float SubPanelWidth() const;
    float SubPanelMaxAvailableWidth() const;
    bool SubPanelVisible() const;
    void CollapseSubPanel();
    void UpdateWaveHighlight();
    void EnsureWaveSelection();
    WaveSpawnGroup* SelectedWaveGroup();
    const WaveSpawnGroup* SelectedWaveGroup() const;
    void PruneWaveCells();
    void DrawTerrainCards();
    void DrawMarkerCards();
    void DrawPortalSlots();
    void DrawPropCards();
    void DrawSettingsSubPanel();
    void DrawModals(const std::vector<LevelFile>& levels, Actions& actions);
    void ExecutePending(Actions& actions);

    void MetadataControls();
    void ModelControls();
    void SelectionControls();
    void AtmosphereControls();
    void TemplateControls();
    void FinishTemplateEdit();
    void ResetTemplateSelection();
    void SpawnTimelineControls();

    Category m_category = Category::Select;
    int m_selectedWave = 0;
    int m_selectedGroup = -1;
    int m_waveDragGroup = -1;
    bool m_waveDragChanged = false;
    bool m_openTriggerPopup = false;
    bool m_openMonsterPicker = false;
    int m_triggerWave = 0;
    int m_monsterTagFilter = 0;
    std::array<char, 48> m_monsterSearch{};

    std::optional<LevelData> m_draft;
    std::optional<WorkspaceSnapshot> m_playtestStash;
    Game m_preview;
    LevelEditorView m_view;
    std::deque<LevelData> m_undo, m_redo;
    std::optional<LevelData> m_strokeBefore, m_uiBefore;
    int m_uiBeforeOwner = 0;
    std::optional<TileCoord> m_lastCell;
    std::optional<PortalAnchor> m_anchor;
    std::optional<int> m_routeSteps;
    bool m_previewInvalid = false;
    RouteStatus m_routeStatus = RouteStatus::Ready;
    std::vector<TileCoord> m_disconnectedSpawns;
    std::vector<TileCoord> m_selection;
    std::optional<TileCoord> m_marqueeAnchor;
    std::vector<TileCoord> m_marqueeBase;
    ClipboardRegion m_clipboard;
    bool m_showPastePreview = false;
    bool m_marqueeShift = false;
    bool m_marqueeDragged = false;
    Refresh m_refresh = Refresh::None;
    bool m_pointerDown = false;
    bool m_strokeAllowed = false;
    bool m_dirty = false;
    bool m_isReadOnly = false;
    bool m_drawerOpen = true;
    float m_leftDrawerWidth = 0.0F;
    float m_autosaveAccum = 0.0F;
    bool m_autosavePending = false;
    bool m_quickSaveRequested = false;

    // Pending guarded transition & modal states.
    PendingKind m_pendingKind = PendingKind::None;
    std::size_t m_pendingLoadIndex = 0;
    bool m_pendingNewCopyCurrent = false;
    bool m_openUnsavedModal = false;
    bool m_openNewModal = false;
    bool m_openSaveAsModal = false;
    bool m_openRenameModal = false;
    bool m_openDeleteModal = false;
    bool m_saveAsThenExecutePending = false;

    std::array<char, 128> m_modalTitle{};
    std::array<char, 64> m_modalKey{};
    int m_modalCols = 16;
    int m_modalRows = 8;
    int m_modalSourceMode = 0; // 0 = blank, 1 = copy current
    std::string m_modalError;
    std::filesystem::path m_modalTargetPath;
    std::string m_modalTargetLabel;

    ToolMode m_toolMode = ToolMode::Select;
    Brush m_brush = Brush::Terrain;
    int m_terrain = 0, m_marker = 0, m_effect = 0, m_prop = 0, m_pair = 0, m_facing = 0, m_color = 0;
    float m_propPillarYaw = 0.0F;
    float m_propFungiYaw = 0.0F;
    bool m_decalTab = false;
    int m_decal = 0;
    float m_scenePropYaw = 0.0F;
    float m_decalYaw = 0.0F;
    float m_decalScale = 1.0F;
    int m_selectedTemplate = 0;
    int m_selectedEvent = 0;
    Pick m_pick = Pick::None;
    int m_pickWave = -1, m_pickGroup = -1;
    int m_rockHp = 6;
    std::string PickError(TileCoord cell) const;
    void UpdatePickView();
    bool CheckMapEdit(LevelData& before);
    void DrawGroupDetails(WaveSpawnGroup& group);
    void DrawTrigger(int wave);
    template<class T> void EditNumber(const char* label, T& value, T low, T high);
    void FinishNumber();
    void FinishWaveDrag();
    std::optional<LevelData> m_numberBefore;
    unsigned m_numberId = 0;
    bool m_numberActive = false;
    std::string m_validationError, m_sizeError;
    float m_defaultWaypointWait = 0.0F;
    float m_batchHeight = kDefaultHighGroundHeight;
    int m_editCols = 16;
    int m_editRows = 8;
    bool m_randomColor = false;
    float m_height = 0.0F;
    std::minstd_rand m_random{437};
    std::array<char, 64> m_filename{};
    std::array<char, 128> m_name{};
    std::optional<LevelData> m_templateBefore;
    EnemyField m_templateField = EnemyField::Count;
    unsigned m_templateItem = 0;
    int m_templateRevision = 0;
    bool m_templateActive = false;
    std::string m_templateError;
    std::string m_selectedKey;
    std::string m_message;
    bool m_messageError = false;
    std::string m_toastText;
    float m_toastTime = 0.0F;
    bool m_toastError = false;
};
