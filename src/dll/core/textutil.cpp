// Реализация помощников UTF-8 (описание — в textutil.h).
//
// Кратко о UTF-8: символ занимает от 1 до 4 байт. Первый байт показывает длину:
//   0xxxxxxx — 1 байт (латиница, цифры), 110xxxxx — 2 байта (кириллица),
//   1110xxxx — 3 байта (например, «▾»), 11110xxx — 4 байта. Продолжающие байты имеют
// вид 10xxxxxx. Биты символа собираются из младших разрядов всех байт.
#include "textutil.h"

namespace textutil {

// Разобрать один символ UTF-8 в строке s, начиная с индекса i; i сдвигается за символ.
uint32_t decodeUtf8At(const char* s, int& i) {
    const auto byte = [&](int k) { return static_cast<unsigned char>(s[k]); };  // байт как 0..255
    const unsigned char c0 = byte(i);
    if (c0 < 0x80) {                       // 1-байтовый символ (ASCII)
        ++i;
        return c0;
    }
    if ((c0 & 0xE0) == 0xC0 && (byte(i + 1) & 0xC0) == 0x80) {  // 2-байтовый
        const uint32_t cp = ((c0 & 0x1Fu) << 6) | (byte(i + 1) & 0x3Fu);
        i += 2;
        return cp;
    }
    if ((c0 & 0xF0) == 0xE0 && (byte(i + 1) & 0xC0) == 0x80 && (byte(i + 2) & 0xC0) == 0x80) {  // 3-байтовый
        const uint32_t cp = ((c0 & 0x0Fu) << 12) | ((byte(i + 1) & 0x3Fu) << 6) | (byte(i + 2) & 0x3Fu);
        i += 3;
        return cp;
    }
    if ((c0 & 0xF8) == 0xF0 && (byte(i + 1) & 0xC0) == 0x80 && (byte(i + 2) & 0xC0) == 0x80 &&
        (byte(i + 3) & 0xC0) == 0x80) {  // 4-байтовый
        const uint32_t cp = ((c0 & 0x07u) << 18) | ((byte(i + 1) & 0x3Fu) << 12) | ((byte(i + 2) & 0x3Fu) << 6) |
                            (byte(i + 3) & 0x3Fu);
        i += 4;
        return cp;
    }
    ++i;  // неверный первый байт: пропустить его
    return 0xFFFFFFFFu;
}

// Кодировать символ (кодовый номер cp) в UTF-8. Обратная операция к decodeUtf8At.
int encodeUtf8(uint32_t cp, char* out) {
    if (cp < 0x80) {
        out[0] = static_cast<char>(cp);
        return 1;
    }
    if (cp < 0x800) {
        out[0] = static_cast<char>(0xC0 | (cp >> 6));
        out[1] = static_cast<char>(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = static_cast<char>(0xE0 | (cp >> 12));
        out[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out[2] = static_cast<char>(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = static_cast<char>(0xF0 | (cp >> 18));
    out[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out[3] = static_cast<char>(0x80 | (cp & 0x3F));
    return 4;
}

// Перевод символ в нижний регистр (для сравнения без учёта регистра). Буквы в этих
// диапазонах идут подряд, поэтому строчная = прописная + 32.
uint32_t foldCp(uint32_t c) {
    if (c >= 'A' && c <= 'Z') return c + 32u;            // латиница
    if (c >= 0x0410 && c <= 0x042F) return c + 32u;      // А..Я -> а..я
    if (c == 0x0401) return 0x0451;                      // Ё -> ё
    return c;
}

// Поиск подстроки без учёта регистра (обе строки в UTF-8).
bool foldedContains(const char* hay, const char* needle) {
    if (needle == nullptr || needle[0] == '\0') return true;  // пустой запрос — подходит всё
    if (hay == nullptr) return false;
    int ni = 0;
    const uint32_t first = foldCp(decodeUtf8At(needle, ni));  // первый символ запроса
    if (first == 0xFFFFFFFFu) return true;
    for (int hi = 0; hay[hi] != '\0';) {
        const int start = hi;      // где начинается проверка
        int hNext = hi;
        const uint32_t hc = foldCp(decodeUtf8At(hay, hNext));  // текущий символ текста
        if (hc != first) {
            hi = hNext;  // не совпал первый символ: идём к следующему символу текста
            continue;
        }
        // Первый символ совпал — сверяем весь запрос, начиная с этого места.
        int h2 = hNext, n2 = ni;
        bool matched = true;
        while (needle[n2] != '\0') {
            if (hay[h2] == '\0') return false;  // текст кончился — совпадений дальше тоже не будет
            if (foldCp(decodeUtf8At(hay, h2)) != foldCp(decodeUtf8At(needle, n2))) {
                matched = false;
                break;
            }
        }
        if (matched) return true;
        hi = start + 1;  // не совпало — сдвигаемся на 1 байт и пробуем снова
    }
    return false;
}

}  // namespace textutil
