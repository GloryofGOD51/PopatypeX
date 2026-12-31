// Отрисовка оверлея классическим (fixed-function) OpenGL в конце каждого кадра:
// нижняя панель координат, ярлыки игроков на карте мира, стрелки на других игроков
// в игровом виде и меню по Insert. Используются только непосредственный режим
// (immediate mode) и одна RGBA-текстура; всё состояние OpenGL сохраняется и
// восстанавливается, поэтому рендерер игры не меняется.
//
// КАК ДОБАВИТЬ НОВЫЙ ЭЛЕМЕНТ НА ЭКРАН:
//   1. добавь данные в OverlayFrame (ниже) и заполни их в App::frameImpl (app/app.cpp);
//   2. добавь метод draw... в класс Overlay и реализуй его в render/overlay_widgets.cpp
//      (там есть готовые помощники: drawText, fillRect, drawTriangle);
//   3. вызови его из Overlay::render (render/overlay.cpp) между сохранением и
//      восстановлением состояния игры.
#pragma once
#include <cstdint>

#include "game/stats.h"
#include "game/javabridge.h"

struct MapState;    // mapbridge.h
class Menu;         // menu.h
struct MenuListCtx;    // menu.h
struct NearbyPlayers;  // playerlist.h

// Состояние данных игры для кадра: WaitingVM — Java-машина ещё не подключена;
// NoPlayer — персонажа нет (главное меню, загрузка); Ok — всё хорошо; Error — ошибка.
enum class OverlayStatus { WaitingVM, NoPlayer, Ok, Error };

// Всё, что нужно одному кадру для отрисовки. Заполняет App::frameImpl.
struct OverlayFrame {
    const PlayerInfo* info = nullptr;  // локальный игрок (в меню может быть null)
    OverlayStatus status = OverlayStatus::WaitingVM;
    const char* error = nullptr;          // показывается при status == Error
    bool drawPanel = true;                // нижняя панель координат
    bool showStale = true;                // запомненные позиции игроков, вышедших из зоны видимости
                                          // (серые ярлыки на карте и стрелки с «был Nс»); false — не рисовать
    const MapState* map = nullptr;        // ярлыки игроков, когда открыта полная карта
    const NearbyPlayers* players = nullptr;  // стрелки на других игроков (игровой вид)
    const Menu* menu = nullptr;           // меню по Insert, когда оно открыто
    const CharacterStats* stats = nullptr;  // живые характеристики для вкладки «Игрок»
    const MenuListCtx* list = nullptr;      // динамические строки меню: навыки, предметы
    int perkLevel = -1;                    // уровень выбранного навыка (UNSAFE / Навыки)
    const char* aboutVersion = nullptr;     // «О проекте»: строка с названием DLL и версией
    bool dragging = false;                   // окно меню сейчас перетаскивают за заголовок
    float mouseX = -1.0f, mouseY = -1.0f;    // курсор (для подсветки строк в меню)
};

// Отрисовщик оверлея.
class Overlay {
public:
    // Раскладка атласа глифов: 16x12 ячеек, 95 печатных ASCII + 96 кириллических (U+0400..U+045F).
    static constexpr int kCols = 16;
    static constexpr int kRows = 12;
    static constexpr int kNumGlyphs = kCols * kRows;
    static constexpr int kAtlasSize = 1024;  // степень двойки (1024x1024 RGBA = 4 МиБ)
    static constexpr int kCellW = 48;        // ширина ячейки глифа
    static constexpr int kCellH = 56;        // высота ячейки глифа
    static constexpr int kCellPad = 4;       // поля внутри ячейки

    Overlay() = default;
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    // Растрирует атлас: текст через GDI (Segoe UI/Tahoma/Arial), а встроенный
    // растровый шрифт — гарантированный запасной вариант. OpenGL-контекст не нужен.
    // Вызывается один раз из потока инициализации; все остальные методы можно
    // использовать только после того, как этот вернул true.
    bool buildFont();

    // Атлас из встроенного 1-битного шрифта (DejaVu Sans Mono). Без GDI, работает везде.
    bool buildEmbeddedFont();

    // Для тестов: подсунуть атлас, сгенерированный снаружи, с той же раскладкой, что buildFont().
    bool setAtlasForTest(const uint32_t* rgba, int w, int h, int cellW, int cellH, int lineH, int fontPx,
                         const int* advances, int numAdvances);

    bool fontReady() const { return atlas_ != nullptr; }

    // Рисует кадр: панель, ярлыки на карте, стрелки, меню. На вызывающем потоке должен
    // быть активен GL-контекст совместимого профиля. false — ничего не нарисовано.
    bool render(int width, int height, const OverlayFrame& frame);

    static int decodeUtf8(const char* s, uint32_t* out, int cap);   // UTF-8 -> кодовые символы
    static int glyphIndex(uint32_t cp);                              // символ -> номер глифа в атласе

    // Где на кольце вокруг игрока находится стрелка по направлению `angle` (радианы
    // экрана, x вправо / y вниз).
    static void arrowGeometry(int width, int height, float angle, float& tipX, float& tipY);

private:
    bool ensureTexture();       // создать текстуру атласа в текущем GL-контексте
    void loadProcs();           // найти функции GL 1.3/2.0
    void setupFixedFunction();  // настроить конвейер fixed-function для 2D-рисования
    // `showStale` = OverlayFrame::showStale: рисовать ли запомненные («устаревшие») позиции.
    void drawPanel(int width, int height, const PlayerInfo& info, OverlayStatus status, const char* error,
                   const MapState* map, bool showStale);
    void drawMapLabels(int width, int height, const MapState& map, bool showStale);
    void drawArrows(int width, int height, const PlayerInfo& local, const NearbyPlayers& players, bool showStale);
    void drawMenu(int width, int height, const OverlayFrame& frame);
    void drawTriangle(float x0, float y0, float x1, float y1, float x2, float y2, const float* rgba);
    float textWidth(const uint32_t* s, int n, float k) const;   // ширина текста в пикселях (k — масштаб)
    void drawText(float x, float y, const uint32_t* s, int n, float k, const float* rgba);
    void drawTextLeftAt(float x, float y, const char* utf8, float k, const float* rgba);
    void fillRect(float x, float y, float w, float h, const float* rgba);  // залить прямоугольник цветом

    uint32_t* atlas_ = nullptr;  // пиксели атласа, RGBA8; строка 0 — верхняя
    int atlasW_ = 0, atlasH_ = 0;
    int cellW_ = 0, cellH_ = 0;
    int lineH_ = 0;   // межстрочный интервал в пикселях атласа
    int fontPx_ = 0;  // размер шрифта атласа в пикселях
    int advance_[kNumGlyphs] = {};  // ширина каждого глифа

    unsigned tex_ = 0;       // GL-текстура атласа
    bool texValid_ = false;  // текстура создана
    void* texContext_ = nullptr;  // GL-контекст, в котором создана текстура
    bool procsLoaded_ = false;
    int glMajor_ = 0;        // старшая цифра версии OpenGL
};
