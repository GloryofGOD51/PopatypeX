// Overlay drawing with classic (fixed-function) OpenGL at the end of every frame:
// the bottom coordinates panel, player cards on the world map, arrows toward other
// players in the world view, and the Insert menu. Uses only immediate mode + one RGBA
// texture, saves and restores all GL state, so the game's renderer never changes.
#pragma once
#include <cstdint>

#include "game/stats.h"
#include "game/javabridge.h"

struct MapState;    // mapbridge.h
class Menu;         // menu.h
struct MenuListCtx;    // menu.h
struct NearbyPlayers;  // playerlist.h

enum class OverlayStatus { WaitingVM, NoPlayer, Ok, Error };

// Everything one frame needs to draw.
struct OverlayFrame {
    const PlayerInfo* info = nullptr;  // the local player (may be null in the menu)
    OverlayStatus status = OverlayStatus::WaitingVM;
    const char* error = nullptr;          // shown when status == Error
    bool drawPanel = true;                // the bottom coordinates panel
    bool showStale = true;                // remembered positions of players who left render range
                                          // (gray map cards and arrows with "был Nс"); off hides them
    const MapState* map = nullptr;        // player cards when the full map is open
    const NearbyPlayers* players = nullptr;  // arrows toward other players (world view)
    const Menu* menu = nullptr;           // the Insert menu when it is open
    const CharacterStats* stats = nullptr;  // live stats for the menu's "Игрок" tab
    const MenuListCtx* list = nullptr;      // dynamic menu content: perk names, item rows
    int perkLevel = -1;                    // the selected perk's level (UNSAFE / Навыки)
    const char* aboutVersion = nullptr;     // О проекте: the DLL name + version line
    bool dragging = false;                   // the menu is being dragged by its title bar
    float mouseX = -1.0f, mouseY = -1.0f;    // hover highlight in the menu
};

class Overlay {
public:
    // Glyph atlas layout: 16x12 cells, 95 printable ASCII + 96 Cyrillic (U+0400..U+045F).
    static constexpr int kCols = 16;
    static constexpr int kRows = 12;
    static constexpr int kNumGlyphs = kCols * kRows;
    static constexpr int kAtlasSize = 1024;  // power of two (1024x1024 RGBA = 4 MiB)
    static constexpr int kCellW = 48;
    static constexpr int kCellH = 56;
    static constexpr int kCellPad = 4;

    Overlay() = default;
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    // Rasterizes the atlas: GDI text (Segoe UI/Tahoma/Arial) with the compiled-in bitmap
    // font as a guaranteed fallback. Needs no OpenGL context. Called once from the init
    // thread; all other methods may only be used after this returns true.
    bool buildFont();

    // Atlas from the compiled-in 1-bit font (DejaVu Sans Mono). No GDI, works everywhere.
    bool buildEmbeddedFont();

    // Test hook: use an externally generated atlas with the same layout as buildFont().
    bool setAtlasForTest(const uint32_t* rgba, int w, int h, int cellW, int cellH, int lineH, int fontPx,
                         const int* advances, int numAdvances);

    bool fontReady() const { return atlas_ != nullptr; }

    // Draws the frame: panel, map cards, arrows, menu. A compatibility-profile GL
    // context must be current on the calling thread. Returns false when nothing was drawn.
    bool render(int width, int height, const OverlayFrame& frame);

    static int decodeUtf8(const char* s, uint32_t* out, int cap);
    static int glyphIndex(uint32_t cp);

    // Where the arrow toward `angle` (screen radians, x right / y down) sits on the ring.
    static void arrowGeometry(int width, int height, float angle, float& tipX, float& tipY);

private:
    bool ensureTexture();
    void loadProcs();
    void setupFixedFunction();
    // `showStale` = OverlayFrame::showStale: whether remembered ("outdated") positions are drawn.
    void drawPanel(int width, int height, const PlayerInfo& info, OverlayStatus status, const char* error,
                   const MapState* map, bool showStale);
    void drawMapLabels(int width, int height, const MapState& map, bool showStale);
    void drawArrows(int width, int height, const PlayerInfo& local, const NearbyPlayers& players, bool showStale);
    void drawMenu(int width, int height, const OverlayFrame& frame);
    void drawTriangle(float x0, float y0, float x1, float y1, float x2, float y2, const float* rgba);
    float textWidth(const uint32_t* s, int n, float k) const;
    void drawText(float x, float y, const uint32_t* s, int n, float k, const float* rgba);
    void drawTextLeftAt(float x, float y, const char* utf8, float k, const float* rgba);
    void fillRect(float x, float y, float w, float h, const float* rgba);

    uint32_t* atlas_ = nullptr;  // RGBA8, row 0 is the top
    int atlasW_ = 0, atlasH_ = 0;
    int cellW_ = 0, cellH_ = 0;
    int lineH_ = 0;   // line spacing in atlas pixels
    int fontPx_ = 0;  // em size of the atlas font in pixels
    int advance_[kNumGlyphs] = {};

    unsigned tex_ = 0;
    bool texValid_ = false;
    void* texContext_ = nullptr;  // GL context the texture was created in
    bool procsLoaded_ = false;
    int glMajor_ = 0;
};
