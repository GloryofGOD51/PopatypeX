// Атлас глифов и рисование текста оверлея.
//
// Шрифт: текст через GDI (Segoe UI / Tahoma / Arial), растеризованный в один RGBA-атлас;
// гарантированный запасной вариант — встроенный растровый шрифт (DejaVu Sans Mono,
// embedded_font.h). Одна ячейка атласа на глиф: 95 печатных ASCII + 96 кириллических
// (U+0400..U+045F). Атлас — это просто картинка 16x12 ячеек; текст рисуется квадратами
// с нужным куском этой картинки (drawText).
#include "render/overlay.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "render/embedded_font.h"
#include "render/gl_platform.h"
#include "render/overlay_internal.h"

using namespace ovl;

#if defined(_WIN32)
#include <windows.h>
#include "core/log.h"
#endif

namespace {
// Ближайшая степень двойки, не меньшая v (размеры GL-текстур должны быть такими).
int nextPow2(int v) {
    int p = 1;
    while (p < v && p < (1 << 30)) p <<= 1;
    return p;
}
}  // namespace

// Номер глифа в атласе для кодового символа: ASCII 32..126 -> 0..94, кириллица
// U+0400..U+045F -> 95..190, всё остальное -> знак вопроса.
int Overlay::glyphIndex(uint32_t cp) {
    if (cp >= 32 && cp <= 126) return static_cast<int>(cp) - 32;
    if (cp >= 0x400 && cp <= 0x45F) return 95 + static_cast<int>(cp - 0x400);
    return '?' - 32;  // неизвестный символ -> знак вопроса
}

// Разобрать UTF-8-строку в массив кодовых символов (не больше cap). Возвращает длину.
int Overlay::decodeUtf8(const char* s, uint32_t* out, int cap) {
    if (cap <= 0) return 0;
    int n = 0;
    size_t i = 0;
    while (s[i] != '\0' && n < cap - 1) {
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
        uint32_t cp = 0xFFFD;  // «заменяющий» символ, если последовательность неверна
        size_t len = 1;
        if (b0 < 0x80) {                       // 1 байт (ASCII)
            cp = b0;
        } else if ((b0 & 0xE0) == 0xC0 && (b1 & 0xC0) == 0x80) {  // 2 байта (кириллица)
            cp = (static_cast<uint32_t>(b0 & 0x1F) << 6) | (b1 & 0x3F);
            len = 2;
        } else if ((b0 & 0xF0) == 0xE0 && (b1 & 0xC0) == 0x80 &&
                   (static_cast<unsigned char>(s[i + 2]) & 0xC0) == 0x80) {  // 3 байта
            cp = (static_cast<uint32_t>(b0 & 0x0F) << 12) | (static_cast<uint32_t>(b1 & 0x3F) << 6) |
                 (static_cast<uint32_t>(s[i + 2]) & 0x3F);
            len = 3;
        } else if ((b0 & 0xF8) == 0xF0 && (b1 & 0xC0) == 0x80 &&
                   (static_cast<unsigned char>(s[i + 2]) & 0xC0) == 0x80 &&
                   (static_cast<unsigned char>(s[i + 3]) & 0xC0) == 0x80) {  // 4 байта
            cp = (static_cast<uint32_t>(b0 & 0x07) << 18) | (static_cast<uint32_t>(b1 & 0x3F) << 12) |
                 (static_cast<uint32_t>(s[i + 2]) & 0x3F) << 6 | (static_cast<uint32_t>(s[i + 3]) & 0x3F);
            len = 4;
        }
        out[n++] = cp;
        i += len;
    }
    out[n] = 0;
    return n;
}

// Собрать атлас из 1-битного шрифта, вшитого в DLL (без GDI; может не удасться только
// при нехватке памяти). Используется и тестами под Linux.
bool Overlay::buildEmbeddedFont() {
    const int cw = embedded_font::kCellW, ch = embedded_font::kCellH, rb = embedded_font::kRowBytes;
    const int aw = nextPow2(kCols * cw), ah = nextPow2(kRows * ch);
    uint32_t* atlas = static_cast<uint32_t*>(calloc(static_cast<size_t>(aw) * ah, 4));
    if (!atlas) return false;
    // Пройти по всем глифам и перенести их биты в атлас: бит 1 -> непрозрачный белый пиксель.
    for (int g = 0; g < kNumGlyphs; ++g) {
        const uint8_t* bits = embedded_font::kBits + static_cast<size_t>(g) * ch * rb;
        const int ox = (g % kCols) * cw, oy = (g / kCols) * ch;  // левый верхний угол ячейки
        for (int y = 0; y < ch; ++y) {
            for (int x = 0; x < cw; ++x) {
                if (bits[y * rb + x / 8] & (0x80 >> (x % 8))) {
                    atlas[static_cast<size_t>(oy + y) * aw + ox + x] = 0xFFFFFFFFu;  // непрозрачный белый (R,G,B,A)
                }
            }
        }
    }
    for (int i = 0; i < kNumGlyphs; ++i) advance_[i] = embedded_font::kAdvance;  // моноширинный
    advance_[kNumGlyphs - 1] = 0;
    atlas_ = atlas;
    atlasW_ = aw;
    atlasH_ = ah;
    cellW_ = cw;
    cellH_ = ch;
    fontPx_ = embedded_font::kFontPx;
    lineH_ = embedded_font::kLineH;
    texValid_ = false;
    tex_ = 0;
    return true;
}

// Собрать атлас из системного шрифта через GDI (Windows). Перебирает шрифты и размеры,
// пока не получится; если ничего не вышло — встроенный шрифт.
bool Overlay::buildFont() {
#if defined(_WIN32)
    // Каждый шаг пишется в журнал: код работает внутри чужого процесса, и журнал —
    // единственный способ узнать, почему на конкретной машине что-то не удалось.
    constexpr int kPad = 2;  // поля вокруг глифа в ячейке

    // Контекст устройства для рисования. Сначала совместимый (в памяти), затем экрана.
    HDC dc = CreateCompatibleDC(nullptr);
    bool deleteDc = true;
    if (!dc) {
        pzlog::printf("font: CreateCompatibleDC failed (error %lu), trying the screen DC", GetLastError());
        dc = GetDC(nullptr);
        deleteDc = false;
    }
    if (!dc) {
        pzlog::printf("font: no DC available (error %lu) -> using the embedded font", GetLastError());
        return buildEmbeddedFont();
    }

    // DIB создаётся до выбора любого шрифта, чтобы контекст был 32-битным цветным
    // (у свежего контекста в памяти есть только монохромный растр 1x1).
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = kAtlasSize;
    bi.bmiHeader.biHeight = -kAtlasSize;  // сверху вниз: строка 0 — верхняя
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        pzlog::printf("font: CreateDIBSection failed (error %lu) -> using the embedded font", GetLastError());
        if (deleteDc) DeleteDC(dc); else ReleaseDC(nullptr, dc);
        return buildEmbeddedFont();
    }
    const HGDIOBJ oldBitmap = SelectObject(dc, dib);
    SetBkMode(dc, TRANSPARENT);                 // без фона — только сами буквы
    SetTextColor(dc, RGB(255, 255, 255));       // белым

    bool ok = false;
    const wchar_t* faces[] = {L"Segoe UI", L"Tahoma", L"Arial"};  // по порядку
    for (int fi = 0; fi < 3 && !ok; ++fi) {
        for (int fontPx = 32; fontPx >= 16 && !ok; fontPx -= 4) {  // от крупного к мелкому
            // Два шрифта: для ASCII и для кириллицы (разные наборы символов).
            HFONT fontAnsi = CreateFontW(-fontPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET,
                                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                         DEFAULT_PITCH | FF_DONTCARE, faces[fi]);
            HFONT fontCyrillic = CreateFontW(-fontPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, RUSSIAN_CHARSET,
                                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                             DEFAULT_PITCH | FF_DONTCARE, faces[fi]);
            if (!fontAnsi || !fontCyrillic) {
                pzlog::printf("font: CreateFontW failed (error %lu)", GetLastError());
                if (fontAnsi) DeleteObject(fontAnsi);
                if (fontCyrillic) DeleteObject(fontCyrillic);
                break;
            }
            const HGDIOBJ oldFont = SelectObject(dc, fontAnsi);

            // Метрики шрифта определяют размер ячейки; ничего не отбрасывается за «слишком крупное».
            TEXTMETRICW tm;
            memset(&tm, 0, sizeof(tm));
            const BOOL gotMetrics = GetTextMetricsW(dc, &tm);
            const int textHeight = gotMetrics ? tm.tmHeight : fontPx + fontPx / 3;
            const int widest = gotMetrics ? tm.tmMaxCharWidth : fontPx;

            // Ширина каждого символа (для продвижения по строке).
            int advAscii[96] = {0};
            int advCyr[96] = {0};
            BOOL gotWidths = GetCharWidth32W(dc, 32, 127, advAscii);
            SelectObject(dc, fontCyrillic);
            gotWidths &= GetCharWidth32W(dc, 0x400, 0x45F, advCyr);
            if (!gotWidths) pzlog::printf("font: GetCharWidth32W failed (error %lu), using default advances", GetLastError());
            int maxAdv = widest;
            for (int i = 0; i < 95; ++i) {
                if (advAscii[i] <= 0) advAscii[i] = fontPx / 2;    // запасная ширина
                if (advAscii[i] > maxAdv) maxAdv = advAscii[i];
            }
            for (int i = 0; i < 96; ++i) {
                if (advCyr[i] <= 0) advCyr[i] = fontPx / 2;
                if (advCyr[i] > maxAdv) maxAdv = advCyr[i];
            }
            const int cellW = maxAdv + 2 * kPad;   // ячейка должна вместить самый широкий глиф
            const int cellH = textHeight + 2 * kPad;
            if (kCols * cellW > kAtlasSize || kRows * cellH > kAtlasSize) {
                // Не помещается в атлас — пробуем меньший размер.
                pzlog::printf("font: '%ls' %d px does not fit (cell %dx%d), trying a smaller size", faces[fi], fontPx,
                              cellW, cellH);
                SelectObject(dc, oldFont);
                DeleteObject(fontAnsi);
                DeleteObject(fontCyrillic);
                continue;
            }

            // Нарисовать каждый глиф с одинаковым смещением внутри своей ячейки — общая базовая линия.
            SelectObject(dc, fontAnsi);
            for (int cp = 32; cp <= 126; ++cp) {
                const int idx = cp - 32;
                const WCHAR ch = static_cast<WCHAR>(cp);
                TextOutW(dc, (idx % kCols) * cellW + kPad, (idx / kCols) * cellH + kPad, &ch, 1);
            }
            SelectObject(dc, fontCyrillic);
            for (int cp = 0x400; cp <= 0x45F; ++cp) {
                const int idx = 95 + (cp - 0x400);
                const WCHAR ch = static_cast<WCHAR>(cp);
                TextOutW(dc, (idx % kCols) * cellW + kPad, (idx / kCols) * cellH + kPad, &ch, 1);
            }
            GdiFlush();  // GDI рисует пакетами: убеждаемся, что биты DIB уже обновились

            // Перенести использованную область в (меньший, со степенью двойки) атлас
            // «белый + прозрачность». В uint32 при little-endian биты лежат как [R, G, B, A] —
            // именно так их ждёт GL_RGBA / GL_UNSIGNED_BYTE.
            const int aw = nextPow2(kCols * cellW), ah = nextPow2(kRows * cellH);
            uint32_t* atlas = static_cast<uint32_t*>(calloc(static_cast<size_t>(aw) * ah, 4));
            size_t ink = 0;  // сколько «чернил» (непрозрачных пикселей) получилось
            const uint8_t* src = static_cast<const uint8_t*>(bits);
            if (atlas) {
                for (int y = 0; y < kRows * cellH; ++y) {
                    for (int x = 0; x < kCols * cellW; ++x) {
                        const uint8_t* p = src + (static_cast<size_t>(y) * kAtlasSize + x) * 4;  // порядок B,G,R,A
                        const uint32_t a = p[0] > p[1] ? (p[0] > p[2] ? p[0] : p[2]) : (p[1] > p[2] ? p[1] : p[2]);
                        if (a > 16) ++ink;
                        atlas[static_cast<size_t>(y) * aw + x] = 0x00FFFFFFu | (a << 24);  // белый с яркостью как альфой
                    }
                }
            }
            pzlog::printf("font: '%ls' %d px -> cell %dx%d, atlas %dx%d, ink %zu, metrics %s", faces[fi], fontPx, cellW,
                          cellH, aw, ah, ink, gotMetrics ? "ok" : "unavailable");

            SelectObject(dc, oldFont);
            DeleteObject(fontAnsi);
            DeleteObject(fontCyrillic);

            if (atlas && ink >= 100) {  // получилось: сохранить атлас и ширины
                for (int i = 0; i < 95; ++i) advance_[i] = advAscii[i];
                for (int i = 0; i < 96; ++i) advance_[95 + i] = advCyr[i];
                advance_[kNumGlyphs - 1] = 0;
                atlas_ = atlas;
                atlasW_ = aw;
                atlasH_ = ah;
                cellW_ = cellW;
                cellH_ = cellH;
                fontPx_ = fontPx;
                lineH_ = textHeight + 4;
                ok = true;
            } else {
                pzlog::printf("font: '%ls' %d px produced no glyphs", faces[fi], fontPx);
                free(atlas);
                memset(bits, 0, static_cast<size_t>(kAtlasSize) * kAtlasSize * 4);  // очистить растр для следующей попытки
            }
        }
    }

    SelectObject(dc, oldBitmap);
    DeleteObject(dib);
    if (deleteDc) DeleteDC(dc); else ReleaseDC(nullptr, dc);

    if (!ok) {
        pzlog::printf("font: GDI text rendering unavailable -> using the embedded font");
        return buildEmbeddedFont();
    }
    return true;
#else
    return buildEmbeddedFont();  // не Windows: только встроенный шрифт
#endif
}

// Для тестов: скопировать готовый атлас с заданной раскладкой.
bool Overlay::setAtlasForTest(const uint32_t* rgba, int w, int h, int cellW, int cellH, int lineH, int fontPx,
                              const int* advances, int numAdvances) {
    if (!rgba || w <= 0 || h <= 0 || cellW <= 0 || cellH <= 0 || lineH <= 0 || fontPx <= 0) return false;
    uint32_t* copy = static_cast<uint32_t*>(malloc(static_cast<size_t>(w) * h * 4));
    if (!copy) return false;
    memcpy(copy, rgba, static_cast<size_t>(w) * h * 4);
    atlas_ = copy;
    atlasW_ = w;
    atlasH_ = h;
    cellW_ = cellW;
    cellH_ = cellH;
    lineH_ = lineH;
    fontPx_ = fontPx;
    memset(advance_, 0, sizeof(advance_));
    for (int i = 0; i < numAdvances && i < kNumGlyphs; ++i) advance_[i] = advances[i];
    texValid_ = false;
    tex_ = 0;
    return true;
}

// Ширина текста из n символов при масштабе k (сумма ширин глифов).
float Overlay::textWidth(const uint32_t* s, int n, float k) const {
    float w = 0.0f;
    for (int i = 0; i < n; ++i) w += static_cast<float>(advance_[glyphIndex(s[i])]) * k;
    return w;
}

// Нарисовать текст из n кодовых символов с левого верхнего угла (x, y), масштаб k.
// Каждый глиф — квадрат с куском текстуры атласа.
void Overlay::drawText(float x, float y, const uint32_t* s, int n, float k, const float* rgba) {
    if (n <= 0) return;
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glColor4fv(rgba);
    const float cw = static_cast<float>(cellW_) * k;
    const float ch = static_cast<float>(cellH_) * k;
    const float iw = 1.0f / static_cast<float>(atlasW_);  // размер одного пикселя атласа в координатах текстуры
    const float ih = 1.0f / static_cast<float>(atlasH_);
    glBegin(GL_QUADS);
    for (int i = 0; i < n; ++i) {
        const int g = glyphIndex(s[i]);
        // Кусок атласа с этим глифом.
        const float u0 = static_cast<float>((g % kCols) * cellW_) * iw;
        const float v0 = static_cast<float>((g / kCols) * cellH_) * ih;
        const float u1 = u0 + static_cast<float>(cellW_) * iw;
        const float v1 = v0 + static_cast<float>(cellH_) * ih;
        glTexCoord2f(u0, v0);
        glVertex2f(x, y);
        glTexCoord2f(u1, v0);
        glVertex2f(x + cw, y);
        glTexCoord2f(u1, v1);
        glVertex2f(x + cw, y + ch);
        glTexCoord2f(u0, v1);
        glVertex2f(x, y + ch);
        x += static_cast<float>(advance_[g]) * k;  // сдвиг к следующему глифу
    }
    glEnd();
}

// UTF-8-строка -> разобрать и нарисовать с выравниванием по левому краю в x.
void Overlay::drawTextLeftAt(float x, float y, const char* utf8, float k, const float* rgba) {
    uint32_t text[96];
    const int n = decodeUtf8(utf8, text, 96);
    if (n <= 0) return;
    drawText(x, y, text, n, k, rgba);
}
