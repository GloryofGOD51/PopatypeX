// То, что рисует оверлей: нижняя панель координат, карточки игроков на открытой карте
// мира, стрелки на других игроков и меню по Insert.
//
// ПРАВИЛА ЗДЕСЬ: все размеры умножаются на масштаб интерфейса s (1.0 при высоте экрана
// 1080); координаты — пиксели окна, (0,0) — левый верхний угол, ось Y вниз. Цвет —
// массив из четырёх чисел RGBA (красный, зелёный, синий, прозрачность), все 0..1.
// Менять цвета удобно в таблице kColor... ниже.
#include "render/overlay.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "game/mapbridge.h"
#include "game/playerlist.h"
#include "ui/menu.h"
#include "render/gl_platform.h"
#include "render/overlay_internal.h"

using namespace ovl;

// ---- Палитра (R, G, B, прозрачность) -----------------------------------------------------------
const float ovl::kColorBorder[4] = {0.45f, 0.75f, 1.00f, 0.55f};      // рамка панелей
const float ovl::kColorBg[4] = {0.09f, 0.10f, 0.13f, 0.88f};          // фон панелей
const float ovl::kColorTitleBg[4] = {0.16f, 0.42f, 0.70f, 0.90f};     // полоса заголовка
const float ovl::kColorTitle[4] = {1.00f, 1.00f, 1.00f, 1.00f};       // текст заголовка
const float ovl::kColorName[4] = {1.00f, 1.00f, 1.00f, 0.92f};        // обычный текст
const float ovl::kColorCoords[4] = {0.62f, 0.92f, 1.00f, 1.00f};      // координаты
const float ovl::kColorSquare[4] = {1.00f, 1.00f, 1.00f, 0.80f};      // клетка
const float ovl::kColorStatus[4] = {1.00f, 0.80f, 0.35f, 1.00f};      // сообщения о состоянии
const float ovl::kColorError[4] = {1.00f, 0.45f, 0.45f, 1.00f};       // ошибки
const float ovl::kColorLocalName[4] = {0.60f, 1.00f, 0.60f, 1.00f};  // имя локального игрока
const float ovl::kColorHint[4] = {1.00f, 1.00f, 1.00f, 0.45f};        // подсказки
const float ovl::kColorMenuBorder[4] = {0.45f, 0.75f, 1.00f, 0.70f};  // рамка меню
const float ovl::kColorMenuBg[4] = {0.08f, 0.09f, 0.12f, 0.94f};      // фон меню
const float ovl::kColorMenuTitleBg[4] = {0.16f, 0.42f, 0.70f, 0.95f}; // заголовок меню
const float ovl::kColorTabActive[4] = {0.20f, 0.48f, 0.78f, 0.95f};   // активная вкладка
const float ovl::kColorTabIdle[4] = {0.13f, 0.15f, 0.20f, 0.90f};     // неактивная вкладка
const float ovl::kColorCheckOff[4] = {0.25f, 0.30f, 0.38f, 1.00f};    // пустой чекбокс
const float ovl::kColorCheckOn[4] = {0.30f, 0.85f, 0.40f, 1.00f};     // отмеченный чекбокс
const float ovl::kColorRowHover[4] = {0.16f, 0.20f, 0.28f, 0.60f};    // строка под курсором
const float ovl::kColorButton[4] = {0.14f, 0.26f, 0.42f, 0.95f};      // кнопка
const float ovl::kColorFlashOk[4] = {0.60f, 1.00f, 0.60f, 1.00f};     // сообщение «успех»
const float ovl::kColorFlashErr[4] = {1.00f, 0.45f, 0.45f, 1.00f};    // сообщение «ошибка»
const float ovl::kColorArrow[4] = {0.40f, 0.95f, 1.00f, 0.95f};       // стрелка на игрока
const float ovl::kColorArrowText[4] = {0.85f, 0.97f, 1.00f, 1.00f};   // подпись у стрелки
const float ovl::kColorStaleName[4] = {0.60f, 0.62f, 0.66f, 1.00f};   // устаревшая метка (серый)
const float ovl::kColorSafe[4] = {0.60f, 1.00f, 0.60f, 1.00f};        // SAFE (зелёный)
const float ovl::kColorStaleArrow[4] = {0.55f, 0.58f, 0.62f, 0.90f};  // стрелка на ушедшего игрока

// Дописать UTF-8-текст к буферу кодовых символов; возвращает новую длину.
int ovl::appendUtf8(uint32_t* dst, int dstLen, int cap, const char* utf8) {
    uint32_t tmp[64];
    const int n = Overlay::decodeUtf8(utf8, tmp, 64);
    for (int i = 0; i < n && dstLen < cap - 1; ++i) dst[dstLen++] = tmp[i];
    dst[dstLen] = 0;
    return dstLen;
}

// « (был 37с)» / « (был 4м)» — сколько времени назад видели запомненную позицию.
int ovl::appendAge(uint32_t* dst, int dstLen, int cap, unsigned ageMs) {
    char buf[32];
    const unsigned sec = ageMs / 1000u;
    if (sec < 3600u)
        snprintf(buf, sizeof(buf), u8" (был %uс)", sec);
    else
        snprintf(buf, sizeof(buf), u8" (был %uм)", sec / 60u);
    return appendUtf8(dst, dstLen, cap, buf);
}

// Настроить конвейер OpenGL для рисования 2D-квадратов с текстурой (состояние игры
// к этому моменту сохранено в Overlay::render и потом будет восстановлено).
void Overlay::setupFixedFunction() {
    // Выключить всё, что может изменить растеризацию текстурированных квадратов.
    glDisable(GL_DEPTH_TEST);       // без проверки глубины: рисуем поверх
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_COLOR_LOGIC_OP);
    glDisable(GL_INDEX_LOGIC_OP);
    glDisable(GL_MULTISAMPLE);
    glDisable(GL_POLYGON_STIPPLE);
    glDisable(GL_LINE_STIPPLE);
    for (int i = 0; i < 6; ++i) glDisable(static_cast<GLenum>(GL_CLIP_PLANE0 + i));  // плоскости отсечения
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);  // писать во все цветовые каналы
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);        // заливать, а не обводить

    // Выключить текстурирование на всех блоках (игра может использовать мультитекстурирование).
    GLint maxUnits = 1;
    if (pGlActiveTexture) {
        glGetIntegerv(GL_MAX_TEXTURE_UNITS, &maxUnits);
        if (maxUnits < 1) maxUnits = 1;
        if (maxUnits > 32) maxUnits = 32;
    }
    for (GLint u = 0; u < maxUnits; ++u) {
        if (pGlActiveTexture) pGlActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + u));
        glDisable(GL_TEXTURE_1D);
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_TEXTURE_3D);
        glDisable(GL_TEXTURE_CUBE_MAP);
        glDisable(GL_TEXTURE_GEN_S);
        glDisable(GL_TEXTURE_GEN_T);
        glDisable(GL_TEXTURE_GEN_R);
        glDisable(GL_TEXTURE_GEN_Q);
    }
    if (pGlActiveTexture) pGlActiveTexture(GL_TEXTURE0);
    // Текстура умножается на цвет: так белый атлас окрашивается в нужный цвет.
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    // Полупрозрачность: итог = цвет*альфа + фон*(1-альфа).
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (pGlBlendEquation) pGlBlendEquation(GL_FUNC_ADD);
}

// Залить прямоугольник цветом.
void Overlay::fillRect(float x, float y, float w, float h, const float* rgba) {
    if (w <= 0.0f || h <= 0.0f) return;
    glDisable(GL_TEXTURE_2D);
    glColor4fv(rgba);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

// ---------------------------------------------------------------------------------------------
// Нижняя панель координат
// ---------------------------------------------------------------------------------------------

// Панель внизу по центру экрана: заголовок, имя и координаты игрока (или состояние),
// подсказка про Insert и, если открыта карта, число игроков в кадре.
void Overlay::drawPanel(int width, int height, const PlayerInfo& info, OverlayStatus status, const char* error,
                          const MapState* map, bool showStale) {
    const float s = clampf(static_cast<float>(height) / 1080.0f, 0.8f, 2.5f);  // масштаб интерфейса
    const float k = (19.0f * s) / static_cast<float>(fontPx_);               // атлас -> экран
    const float lineH = static_cast<float>(lineH_) * k;
    const float padX = 20.0f * s, padY = 12.0f * s, margin = 28.0f * s, gap = 6.0f * s;

    // Строки панели: текст, цвет и масштаб каждой.
    struct Line {
        uint32_t text[160];
        int n;
        const float* color;
        float scale;
    };
    Line lines[6];
    int lineCount = 0;
    auto add = [&](const char* utf8, const float* color, float scale) {
        if (lineCount >= 5) return;  // не больше пяти строк
        Line& l = lines[lineCount++];
        l.n = decodeUtf8(utf8, l.text, 160);
        l.color = color;
        l.scale = scale;
    };

    add(u8"Координаты игрока", kColorTitle, 1.0f);
    if (status == OverlayStatus::Ok) {
        // «Персонаж: <имя>» — имя пришло как кодовые символы, добавляем их вручную.
        Line& nameLine = lines[lineCount++];
        nameLine.n = decodeUtf8(u8"Персонаж: ", nameLine.text, 160);
        for (int i = 0; i < info.nameLen && nameLine.n < 158; ++i) nameLine.text[nameLine.n++] = info.name[i];
        nameLine.text[nameLine.n] = 0;
        nameLine.color = kColorName;
        nameLine.scale = 1.0f;

        char buf[192];
        snprintf(buf, sizeof(buf), "X: %.2f   Y: %.2f   Z: %.2f", static_cast<double>(info.x),
                 static_cast<double>(info.y), static_cast<double>(info.z));
        add(buf, kColorCoords, 1.0f);
        if (info.hasSquare) {
            snprintf(buf, sizeof(buf), u8"Клетка: %d, %d, %d", info.sqX, info.sqY, info.sqZ);
        } else {
            snprintf(buf, sizeof(buf), "%s", u8"Клетка: -");
        }
        add(buf, kColorSquare, 1.0f);
    } else if (status == OverlayStatus::WaitingVM) {
        add(u8"Поиск Java VM...", kColorStatus, 1.0f);
    } else if (status == OverlayStatus::NoPlayer) {
        add(u8"Персонаж не найден (главное меню)", kColorStatus, 1.0f);
    } else {
        add(u8"Ошибка:", kColorError, 1.0f);
        add(error ? error : "unknown error", kColorError, 1.0f);
    }
    add(u8"Insert - меню", kColorHint, 0.85f);
    if (map && map->open) {  // открыта карта: сколько ярлыков сейчас рисуется
        char buf[96];
        int shown = 0;  // те же карточки, что рисует слой карты (устаревшие — только если разрешено)
        for (int i = 0; i < map->count; ++i)
            if (showStale || !map->labels[i].info.stale) ++shown;
        if (shown > 0) {
            snprintf(buf, sizeof(buf), u8"Карта: игроков в кадре %d", shown);
        } else {
            snprintf(buf, sizeof(buf), "%s", u8"Карта: нет игроков в кадре");
        }
        add(buf, kColorStatus, 0.85f);
    }

    // Размер панели — по самой широкой строке; позиция — внизу по центру.
    float textW = 0.0f;
    for (int i = 0; i < lineCount; ++i) {
        const float w = textWidth(lines[i].text, lines[i].n, k * lines[i].scale);
        if (w > textW) textW = w;
    }
    const float panelW = textW + 2.0f * padX;
    const float panelH = static_cast<float>(lineCount) * lineH + gap + 2.0f * padY;
    const float x0 = (static_cast<float>(width) - panelW) * 0.5f;
    const float y0 = static_cast<float>(height) - panelH - margin;

    fillRect(x0, y0, panelW, panelH, kColorBorder);                      // рамка (1 пиксель)
    fillRect(x0 + 1, y0 + 1, panelW - 2, panelH - 2, kColorBg);         // фон
    fillRect(x0 + 1, y0 + 1, panelW - 2, padY + lineH, kColorTitleBg);  // полоса заголовка

    float y = y0 + padY;
    for (int i = 0; i < lineCount; ++i) {
        drawText(x0 + padX, y, lines[i].text, lines[i].n, k * lines[i].scale, lines[i].color);
        y += lineH * lines[i].scale;
        if (i == 0) y += gap;  // небольшой отступ после заголовка
    }
}

// Небольшая карточка на каждого игрока рядом с его позицией на открытой карте мира.
void Overlay::drawMapLabels(int width, int height, const MapState& map, bool showStale) {
    const float s = clampf(static_cast<float>(height) / 1080.0f, 0.8f, 2.5f);
    const float k = (16.0f * s) / static_cast<float>(fontPx_);  // чуть мельче основной панели
    const float lineH = static_cast<float>(lineH_) * k;
    const float padX = 10.0f * s, padY = 8.0f * s;
    const float anchorOff = 16.0f * s, rowGap = 4.0f * s;  // отступ от точки игрока и между карточками

    // Уже размещённые карточки — чтобы новые не ложились поверх них.
    struct Placed {
        float x, y, w, h;
    };
    Placed placed[MapState::kMaxLabels];
    int placedCount = 0;

    char buf[112];
    for (int i = 0; i < map.count && i < MapState::kMaxLabels; ++i) {
        const MapLabel& label = map.labels[i];
        if (label.info.stale && !showStale) continue;  // чекбокс «Устаревшие метки» выключен
        // Три строки карточки: имя, координаты, клетка.
        snprintf(buf, sizeof(buf), "X: %.2f  Y: %.2f  Z: %.2f", static_cast<double>(label.info.x),
                 static_cast<double>(label.info.y), static_cast<double>(label.info.z));
        uint32_t coords[96];
        const int coordsLen = decodeUtf8(buf, coords, 96);
        uint32_t cell[96];
        if (label.info.hasSquare) {
            snprintf(buf, sizeof(buf), u8"Клетка: %d, %d, %d", label.info.sqX, label.info.sqY, label.info.sqZ);
        } else {
            snprintf(buf, sizeof(buf), "%s", u8"Клетка: -");
        }
        const int cellLen = decodeUtf8(buf, cell, 96);

        // Ширина карточки — по самой длинной строке (для устаревших к имени добавляется возраст).
        float textW = textWidth(label.info.name, label.info.nameLen, k);
        if (label.info.stale) {
            uint32_t tmp[PlayerInfo::kNameMax + 24];
            int tmpLen = label.info.nameLen;
            if (tmpLen > PlayerInfo::kNameMax) tmpLen = PlayerInfo::kNameMax;
            memcpy(tmp, label.info.name, static_cast<size_t>(tmpLen) * sizeof(uint32_t));
            tmp[tmpLen] = 0;
            tmpLen = appendAge(tmp, tmpLen, PlayerInfo::kNameMax + 24, label.info.ageMs);
            textW = textWidth(tmp, tmpLen, k);
        }
        const float coordsW = textWidth(coords, coordsLen, k);
        const float cellW = textWidth(cell, cellLen, k);
        if (coordsW > textW) textW = coordsW;
        if (cellW > textW) textW = cellW;

        const float panelW = textW + 2.0f * padX;
        const float panelH = 3.0f * lineH + 2.0f * padY;
        float x = label.screenX + anchorOff;   // справа от точки игрока
        float y = label.screenY - panelH * 0.5f;  // по вертикали — по центру точки

        // Карточка не должна выйти за экран и не должна лечь поверх уже нарисованной.
        if (x + panelW > static_cast<float>(width)) x = label.screenX - anchorOff - panelW;  // не влезла справа — ставим слева
        if (y < 0.0f) y = 0.0f;
        if (y + panelH > static_cast<float>(height)) y = static_cast<float>(height) - panelH;
        for (int attempt = 0; attempt < 8; ++attempt) {
            bool overlaps = false;
            for (int j = 0; j < placedCount; ++j) {
                const Placed& p = placed[j];
                if (x < p.x + p.w && x + panelW > p.x && y < p.y + p.h && y + panelH > p.y) {
                    overlaps = true;
                    break;
                }
            }
            if (!overlaps) break;
            y += panelH + rowGap;  // пересекается — сдвигаем вниз
            if (y + panelH > static_cast<float>(height)) break;
        }
        placed[placedCount].x = x;
        placed[placedCount].y = y;
        placed[placedCount].w = panelW;
        placed[placedCount].h = panelH;
        ++placedCount;

        // Рамка, фон и три строки.
        fillRect(x, y, panelW, panelH, kColorBorder);
        fillRect(x + 1, y + 1, panelW - 2, panelH - 2, kColorBg);
        const float ty = y + padY;
        if (label.info.stale) {
            // Запомненная позиция: серое имя + сколько секунд назад её видели.
            uint32_t staleName[PlayerInfo::kNameMax + 24];
            int staleLen = label.info.nameLen;
            if (staleLen > PlayerInfo::kNameMax) staleLen = PlayerInfo::kNameMax;
            memcpy(staleName, label.info.name, static_cast<size_t>(staleLen) * sizeof(uint32_t));
            staleName[staleLen] = 0;
            staleLen = appendAge(staleName, staleLen, PlayerInfo::kNameMax + 24, label.info.ageMs);
            drawText(x + padX, ty, staleName, staleLen, k, kColorStaleName);
        } else {
            // Живая позиция: свой игрок — зелёным, чужие — белым.
            drawText(x + padX, ty, label.info.name, label.info.nameLen, k,
                     label.info.remote ? kColorName : kColorLocalName);
        }
        drawText(x + padX, ty + lineH, coords, coordsLen, k, kColorCoords);
        drawText(x + padX, ty + 2.0f * lineH, cell, cellLen, k, kColorSquare);
    }
}

// Позиция острия стрелки: на кольце вокруг центра экрана (в игровом виде там свой игрок).
void Overlay::arrowGeometry(int width, int height, float angle, float& tipX, float& tipY) {
    const float cx = static_cast<float>(width) * 0.5f;
    const float cy = static_cast<float>(height) * 0.5f;
    const float s = menuUiScale(height);
    const float R = (width < height ? static_cast<float>(width) : static_cast<float>(height)) * 0.30f - 30.0f * s;  // радиус кольца
    tipX = cx + cosf(angle) * R;
    tipY = cy + sinf(angle) * R;
}

// Залить треугольник цветом (по трём вершинам).
void Overlay::drawTriangle(float x0, float y0, float x1, float y1, float x2, float y2, const float* rgba) {
    glDisable(GL_TEXTURE_2D);
    glColor4fv(rgba);
    glBegin(GL_TRIANGLES);
    glVertex2f(x0, y0);
    glVertex2f(x1, y1);
    glVertex2f(x2, y2);
    glEnd();
}

// Стрелки на других игроков по кольцу вокруг центра экрана; рядом — имя и расстояние.
void Overlay::drawArrows(int width, int height, const PlayerInfo& local, const NearbyPlayers& players,
                         bool showStale) {
    const float s = menuUiScale(height);
    const float k = (15.0f * s) / static_cast<float>(fontPx_);
    const float lineH = static_cast<float>(lineH_) * k;

    int drawn = 0;
    for (int i = 0; i < players.count && drawn < 24; ++i) {  // не больше 24 стрелок
        const PlayerInfo& p = players.players[i];
        if (!p.remote) continue;  // на себя стрелка не нужна
        if (p.stale && !showStale) continue;  // чекбокс «Устаревшие метки» выключен
        // Направление от своего игрока к цели.
        const float dx = p.x - local.x;
        const float dy = p.y - local.y;
        if (dx * dx + dy * dy < 1.0f) continue;  // стоим на одной клетке
        const float angle = atan2f(dy, dx);  // мировая ось x — вправо на экране, мировая y — вниз

        // Сам треугольник стрелки: остриё на кольце, основание — позади него.
        float tipX = 0.0f, tipY = 0.0f;
        arrowGeometry(width, height, angle, tipX, tipY);
        const float len = 20.0f * s, halfW = 7.0f * s;
        const float dirX = cosf(angle), dirY = sinf(angle);
        const float baseX = tipX - dirX * len, baseY = tipY - dirY * len;
        drawTriangle(tipX, tipY, baseX - dirY * halfW, baseY + dirX * halfW, baseX + dirY * halfW,
                     baseY - dirX * halfW, p.stale ? kColorStaleArrow : kColorArrow);

        // Подпись: имя цели и расстояние, сразу за остриём.
        char buf[128];
        int nameLen = 0;
        for (int c = 0; c < p.nameLen && c < 40; ++c) {
            // Имя хранится как кодовые символы — кодируем его обратно в UTF-8.
            const uint32_t cp = p.name[c];
            if (cp < 0x80) {
                if (nameLen < 100) buf[nameLen++] = static_cast<char>(cp);
            } else if (cp < 0x800) {
                if (nameLen < 99) {
                    buf[nameLen++] = static_cast<char>(0xC0 | (cp >> 6));
                    buf[nameLen++] = static_cast<char>(0x80 | (cp & 0x3F));
                }
            } else {
                if (nameLen < 98) {
                    buf[nameLen++] = static_cast<char>(0xE0 | (cp >> 12));
                    buf[nameLen++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    buf[nameLen++] = static_cast<char>(0x80 | (cp & 0x3F));
                }
            }
        }
        const int dist = static_cast<int>(sqrtf(dx * dx + dy * dy) + 0.5f);  // клетки ~ метры
        if (p.stale) {
            snprintf(buf + nameLen, sizeof(buf) - static_cast<size_t>(nameLen), u8"  %dм·был %uс", dist,
                     p.ageMs / 1000u);
        } else {
            snprintf(buf + nameLen, sizeof(buf) - static_cast<size_t>(nameLen), u8"  %dм", dist);
        }

        // Позиция подписи: за остриём по направлению стрелки; не выходить за края экрана.
        uint32_t text[112];
        int n = decodeUtf8(buf, text, 112);
        if (n <= 0) n = 1;
        const float w = textWidth(text, n, k);
        float tx = tipX + dirX * (14.0f * s);
        float ty = tipY + dirY * (14.0f * s) - lineH * 0.5f;
        if (dirX < 0.0f) tx -= w;  // стрелка влево: подпись тоже ставим левее
        if (tx < 4.0f) tx = 4.0f;
        if (tx + w > static_cast<float>(width) - 4.0f) tx = static_cast<float>(width) - w - 4.0f;
        if (ty < 4.0f) ty = 4.0f;
        if (ty + lineH > static_cast<float>(height) - 4.0f) ty = static_cast<float>(height) - lineH - 4.0f;
        drawText(tx, ty, text, n, k, p.stale ? kColorStaleName : kColorArrowText);
        ++drawn;
    }
}

// ---------------------------------------------------------------------------------------------
// Меню по Insert
// ---------------------------------------------------------------------------------------------

// Рисует окно меню: рамку, заголовок, вкладки, строки (чекбоксы, кнопки, текст),
// раскрытый список навыков, строку результата и подсказку.
void Overlay::drawMenu(int width, int height, const OverlayFrame& frame) {
    const Menu& menu = *frame.menu;
    const MenuListCtx* ctx = frame.list;
    // Геометрия та же, что при проверке кликов, — картинка и «зоны нажатия» совпадают.
    const MenuLayout L = menuLayout(width, height, menu.tab, menu.subTab, menu.posX, menu.posY, ctx);
    const float s = L.uiScale;
    // Масштаб — по РЕАЛЬНОЙ высоте глифа, а не по запрошенному размеру шрифта: на экранах
    // с высокой плотностью GDI создаёт шрифты заметно крупнее, и подписи вылезали за окно.
    const float k = (16.0f * s) / static_cast<float>(lineH_);
    const float lineH = static_cast<float>(lineH_) * k;
    const float mx = frame.mouseX, my = frame.mouseY;
    const PlayerInfo empty;
    const PlayerInfo& info = frame.info != nullptr ? *frame.info : empty;

    // Окно, рамка и полоса заголовка (она подсвечивается при наведении и перетаскивании).
    fillRect(L.window.x, L.window.y, L.window.w, L.window.h, kColorMenuBorder);
    fillRect(L.window.x + 1, L.window.y + 1, L.window.w - 2, L.window.h - 2, kColorMenuBg);
    fillRect(L.titleBar.x, L.titleBar.y, L.titleBar.w, L.titleBar.h,
             frame.dragging || menuRectHit(L.titleBar, mx, my) ? kColorTitleBg : kColorMenuTitleBg);
    // Текст заголовка: «PopatypeX1 · <вкладка>», для UNSAFE — ещё и подвкладка.
    char title[64];
    snprintf(title, sizeof(title), u8"PopatypeX1  ·  %s%s", menuTabLabel(menu.tab),
             menu.tab == 3 ? u8" / " : (menu.tab == 2 ? u8" · клиентское" : ""));
    if (menu.tab == 3) {
        const char* sub = menuSubTabLabel(menu.subTab);
        char tmp[80];
        snprintf(tmp, sizeof(tmp), u8"PopatypeX1  ·  %s / %s", menuTabLabel(menu.tab), sub);
        drawTextLeftAt(L.window.x + 12.0f * s, L.titleBar.y + 1.0f + (L.titleBar.h - lineH) * 0.5f, tmp, k, kColorTitle);
    } else {
        drawTextLeftAt(L.window.x + 12.0f * s, L.titleBar.y + 1.0f + (L.titleBar.h - lineH) * 0.5f, title, k, kColorTitle);
    }

    // Вкладки: активная, под курсором и обычная; текст SAFE зелёный, UNSAFE и «Предметы» — красный.
    for (int i = 0; i < L.tabCount; ++i) {
        const bool active = (i == menu.tab);
        const bool hover = menuRectHit(L.tabs[i], mx, my);
        const float* color = active ? kColorTabActive : (hover ? kColorRowHover : kColorTabIdle);
        fillRect(L.tabs[i].x, L.tabs[i].y, L.tabs[i].w, L.tabs[i].h, color);
        drawTextLeftAt(L.tabs[i].x + 8.0f * s, L.tabs[i].y + 1.0f + (L.tabs[i].h - lineH) * 0.5f, menuTabLabel(i), k,
                       active ? kColorTitle
                              : (i == 2 ? kColorSafe : (i == 3 || i == 4 ? kColorFlashErr : kColorName)));
    }
    // Подвкладки (только у UNSAFE).
    for (int i = 0; i < L.subTabCount; ++i) {
        const bool active = (i == menu.subTab);
        const bool hover = menuRectHit(L.subTabs[i], mx, my);
        fillRect(L.subTabs[i].x, L.subTabs[i].y, L.subTabs[i].w, L.subTabs[i].h,
                 active ? kColorTabActive : (hover ? kColorRowHover : kColorTabIdle));
        drawTextLeftAt(L.subTabs[i].x + 8.0f * s, L.subTabs[i].y + 1.0f + (L.subTabs[i].h - lineH) * 0.5f,
                       menuSubTabLabel(i), k, active ? kColorTitle : kColorName);
    }

    // Строки: чекбоксы, кнопки и информационные строки (включая динамические — тот же
    // набор строк, что использует проверка кликов, поэтому картинка и клики совпадают).
    MenuRow table[MenuLayout::kMaxRows];
    const int tableCount = menuBuildRows(menu.tab, menu.subTab, ctx, table, MenuLayout::kMaxRows);
    char buf[192];
    for (int i = 0; i < L.rowCount && i < tableCount; ++i) {
        const MenuRow& row = table[i];
        const MenuRect& r = L.rows[i];
        const float ty = r.y + (r.h - lineH) * 0.5f;  // текст по центру строки по вертикали
        switch (row.kind) {
            case RowKind::Check: {  // ЧЕКБОКС: квадратик с состоянием + подпись
                const bool checked = menu.isOn(row.action);
                const bool hover = menuRectHit(r, mx, my);
                if (hover) fillRect(r.x, r.y, r.w, r.h, kColorRowHover);
                const float box = 15.0f * s;
                const float by = r.y + (r.h - box) * 0.5f;
                fillRect(r.x, by, box, box, kColorMenuBorder);                                     // рамка
                fillRect(r.x + 2, by + 2, box - 4, box - 4, checked ? kColorCheckOn : kColorCheckOff);  // внутренность
                drawTextLeftAt(r.x + box + 10.0f * s, ty, row.label, k, kColorName);
                break;
            }
            case RowKind::Button: {  // КНОПКА: рамка, фон и подпись
                const bool hover = menuRectHit(r, mx, my);
                fillRect(r.x, r.y, r.w, r.h, kColorMenuBorder);
                fillRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, hover ? kColorTabActive : kColorButton);
                const char* label = row.label;
                if (row.action == MenuAction::SkillPick) label = (ctx != nullptr ? ctx->skillLabel : nullptr);  // «Навык: ...»
                if (label == nullptr) label = "?";
                drawTextLeftAt(r.x + 10.0f * s, ty, label, k, kColorTitle);
                if (row.action == MenuAction::ItemGive) {  // у строки предмета правая зона выдаёт x10
                    if (mx >= r.x + r.w * 0.78f && hover)
                        fillRect(r.x + r.w * 0.78f, r.y + 1, r.w * 0.22f - 1.0f, r.h - 2, kColorTabActive);
                    drawTextLeftAt(r.x + r.w - 56.0f * s, ty, u8"×10", k * 0.85f, kColorHint);
                }
                break;
            }
            case RowKind::Info: {  // ИНФОРМАЦИОННАЯ СТРОКА: текст собирается из живых данных
                const float* color = kColorCoords;
                buf[0] = '\0';
                const CharacterStats st = frame.stats != nullptr ? *frame.stats : CharacterStats();
                // Процент характеристики: сколько процентов составляет значение от диапазона min..max.
                auto pct = [](const StatValue& v, bool& ok) {
                    ok = v.valid;
                    return v.valid && v.max > v.min ? (v.value - v.min) / (v.max - v.min) * 100.0f : 0.0f;
                };
                // КАК ДОБАВИТЬ НОВУЮ ИНФОРМАЦИОННУЮ СТРОКУ: добавь значение в InfoId (ui/menu.h),
                // добавь MENU_ROW_INFO(InfoId::...) в таблицу menu.cpp и case здесь.
                switch (row.info) {
                    case InfoId::PosXY:
                        snprintf(buf, sizeof(buf), u8"Позиция: X %.2f  Y %.2f  Z %.2f", static_cast<double>(info.x),
                                 static_cast<double>(info.y), static_cast<double>(info.z));
                        break;
                    case InfoId::Cell:
                        if (info.hasSquare)
                            snprintf(buf, sizeof(buf), u8"Клетка: %d, %d, %d", info.sqX, info.sqY, info.sqZ);
                        else
                            snprintf(buf, sizeof(buf), "%s", u8"Клетка: -");
                        break;
                    case InfoId::StatHealth:
                        if (st.health >= 0.0f)
                            snprintf(buf, sizeof(buf), u8"Здоровье: %.1f %%", static_cast<double>(st.health));
                        else
                            snprintf(buf, sizeof(buf), "%s", u8"Здоровье: -");
                        break;
                    // Шесть характеристик с общим форматом «Название: N% (значение)».
                    case InfoId::StatEndurance:
                    case InfoId::StatHunger:
                    case InfoId::StatThirst:
                    case InfoId::StatPanic:
                    case InfoId::StatFatigue:
                    case InfoId::StatDrunkenness: {
                        static const char* const kNames[] = {u8"Выносливость", u8"Голод", u8"Жажда", u8"Паника", u8"Усталость",
                                                             u8"Опьянение"};
                        const int idx = static_cast<int>(row.info) - static_cast<int>(InfoId::StatEndurance);  // 0..5
                        const StatValue& v = (idx == 0)   ? st.endurance
                                             : (idx == 1) ? st.hunger
                                             : (idx == 2) ? st.thirst
                                             : (idx == 3) ? st.panic
                                             : (idx == 4) ? st.fatigue
                                                          : st.intoxication;
                        bool ok = false;
                        const float p = pct(v, ok);
                        if (ok)
                            snprintf(buf, sizeof(buf), u8"%s: %.1f %%  (%.3f)", kNames[idx < 6 ? idx : 0],
                                     static_cast<double>(p), static_cast<double>(v.value));
                        else
                            snprintf(buf, sizeof(buf), u8"%s: -", kNames[idx < 6 ? idx : 0]);
                        break;
                    }
                    case InfoId::StatTemp:
                        if (st.temperature.valid)
                            snprintf(buf, sizeof(buf), u8"Температура тела: %.1f  (%.0f..%.0f)", static_cast<double>(st.temperature.value),
                                     static_cast<double>(st.temperature.min), static_cast<double>(st.temperature.max));
                        else
                            snprintf(buf, sizeof(buf), "%s", u8"Температура тела: -");
                        break;
                    case InfoId::StatWeight:
                        if (st.weight >= 0.0f)
                            snprintf(buf, sizeof(buf), u8"Вес: %.1f кг", static_cast<double>(st.weight));
                        else
                            snprintf(buf, sizeof(buf), "%s", u8"Вес: -");
                        break;
                    case InfoId::StatInfection:
                        if (st.infected < 0)
                            snprintf(buf, sizeof(buf), "%s", u8"Инфекция: -");
                        else if (st.infected > 0)
                            snprintf(buf, sizeof(buf), "%s", u8"Инфекция: ДА");
                        else
                            snprintf(buf, sizeof(buf), "%s", u8"Инфекция: нет");
                        break;
                    // Предупреждения разделов.
                    case InfoId::WarnSafe:
                        snprintf(buf, sizeof(buf), "%s", u8"Клиентское отображение, состояние мира не меняет");
                        color = kColorSafe;
                        break;
                    case InfoId::WarnUnsafe:
                        snprintf(buf, sizeof(buf), "%s", u8"Меняет состояние персонажа: на сервере за это банят");
                        color = kColorFlashErr;
                        break;
                    case InfoId::WarnItems:
                        snprintf(buf, sizeof(buf), "%s",
                                 u8"Выдача предметов: в мультиплеере видна серверу (банят)");
                        color = kColorFlashErr;
                        break;
                    case InfoId::SearchLine: {  // «Поиск: <запрос>_» — курсор обозначен знаком _
                        const char* q = menu.itemSearch;
                        char shown[48];
                        snprintf(shown, sizeof(shown), "%s", q);
                        const size_t qlen = strlen(shown);
                        if (qlen + 1 < sizeof(shown)) {
                            shown[qlen] = '_';
                            shown[qlen + 1] = '\0';
                        }
                        snprintf(buf, sizeof(buf), u8"Поиск: %s", shown);
                        color = kColorName;
                        break;
                    }
                    case InfoId::ItemCount:  // «Найдено: N из M»
                        if (ctx != nullptr && ctx->itemTotal > 0)
                            snprintf(buf, sizeof(buf), u8"Найдено: %d из %d", ctx->itemTotal, ctx->catalogCount);
                        else if (ctx != nullptr && ctx->catalogCount > 0)
                            snprintf(buf, sizeof(buf), "%s", u8"Ничего не найдено - измените поиск");
                        else
                            snprintf(buf, sizeof(buf), "%s", u8"Список предметов ещё загружается");
                        color = kColorHint;
                        break;
                    case InfoId::SkillCurrent:  // уровень выбранного навыка
                        if (frame.perkLevel >= 0)
                            snprintf(buf, sizeof(buf), u8"Уровень: %d", frame.perkLevel);
                        else
                            snprintf(buf, sizeof(buf), "%s", u8"Уровень: -");
                        color = kColorName;
                        break;
                    case InfoId::AboutTitle:  // «О проекте»: название DLL + версия, в самом верху
                        snprintf(buf, sizeof(buf), "%s",
                                 frame.aboutVersion != nullptr ? frame.aboutVersion : "PopatypeX1");
                        color = kColorName;
                        break;
                    case InfoId::AboutText:  // «О проекте»: строка-заглушка под версией
                        snprintf(buf, sizeof(buf), "%s", "text");
                        color = kColorName;
                        break;
                    default:
                        break;
                }
                drawTextLeftAt(r.x, ty, buf, k, color);
                break;
            }
        }
    }

    // Раскрытый список навыков рисуется ПОВЕРХ строк под строкой «Навык».
    if (L.dropCount > 0) {
        fillRect(L.dropList.x - 2.0f * s, L.dropList.y - 2.0f * s, L.dropList.w + 4.0f * s,
                 L.dropList.h + 4.0f * s, kColorMenuBorder);
        fillRect(L.dropList.x, L.dropList.y, L.dropList.w, L.dropList.h, kColorMenuBg);
        // Видимые строки списка; выбранная подсвечена.
        for (int i = 0; i < L.dropCount; ++i) {
            const MenuRect& r = L.dropRows[i];
            const int index = menu.skillScroll + i;
            const bool selected = (index == menu.skillSel);
            const bool hover = menuRectHit(r, mx, my);
            if (selected || hover)
                fillRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, selected ? kColorTabActive : kColorRowHover);
            const char* name = "?";
            if (ctx != nullptr && ctx->skillNames != nullptr && index >= 0 && index < ctx->skillCount &&
                ctx->skillNames[index] != nullptr)
                name = ctx->skillNames[index];
            else if (ctx == nullptr || ctx->skillCount <= 0)
                name = u8"(список навыков ещё загружается)";
            drawTextLeftAt(r.x + 10.0f * s, r.y + (r.h - lineH) * 0.5f, name, k,
                           selected ? kColorTitle : kColorName);
        }
        for (int i = 0; i < 2; ++i) {  // кнопки листания: вверх и вниз
            const MenuRect& r = i == 0 ? L.dropUp : L.dropDown;
            const bool hover = menuRectHit(r, mx, my);
            fillRect(r.x, r.y, r.w, r.h, kColorMenuBorder);
            fillRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, hover ? kColorTabActive : kColorButton);
            drawTextLeftAt(r.x + 8.0f * s, r.y + (r.h - lineH) * 0.5f, i == 0 ? u8"▲ выше" : u8"ниже ▼", k * 0.85f,
                           kColorTitle);
        }
    }

    // Строка результата последнего действия (зелёная — успех, красная — неудача) и подсказка.
    char flash[96];
    if (menu.flashText(flash, sizeof(flash))) {
        drawTextLeftAt(L.flashLine.x, L.flashLine.y + (L.flashLine.h - lineH) * 0.5f, flash, k,
                       menu.flashOk() ? kColorFlashOk : kColorFlashErr);
    }
    drawTextLeftAt(L.hintLine.x, L.hintLine.y + 2.0f * s, u8"Insert - закрыть  ·  ЛКМ - выбрать  ·  тащить за заголовок", k * 0.9f,
                   kColorHint);
}
