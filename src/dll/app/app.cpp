// Реализация приложения (общее описание — в app.h). Это самый «верхний» файл: отсюда
// видно весь путь одного кадра — от нажатия клавиши до пикселей на экране.
#include "app/app.h"

#include <cstdio>
#include <cstring>

#include "app/hooks.h"
#include "app/settings.h"
#include "core/jniutil.h"
#include "game/cheatsync.h"
#include "core/log.h"
#include "render/gl_platform.h"  // glGetIntegerv — для строк диагностики с размером viewport

App App::g_app;

namespace {
// Название и версия: показываются вверху вкладки «О проекте» и в первой строке журнала.
constexpr const char* kVersion = "PopatypeX1 4.4 (Build 42.23 API, modular)";
}  // namespace

// ---------------------------------------------------------------------------------------------
// Запуск (рабочий поток, стартует из DllMain)
// ---------------------------------------------------------------------------------------------

// Инициализация: журнал -> ожидание OpenGL и Java-машины -> шрифт -> настройки -> хуки.
void App::start(HMODULE module) {
    module_ = module;  // дескриптор нашей DLL: через него кнопка деинжекта её выгрузит
    pzlog::open(module);
    pzlog::printf("%s loaded (PID %lu)", kVersion, GetCurrentProcessId());

    // opengl32.dll появляется, когда игра создаёт окно (при запуске с --wait это может
    // быть чуть позже инъекции) — ждём до 30 секунд.
    for (int i = 0; i < 300 && GetModuleHandleW(L"opengl32.dll") == nullptr; ++i) Sleep(100);

    // Java-машина существует с самого начала процесса игры, но на всякий случай ждём.
    for (int i = 0; i < 300 && !bridge_.attachToVM(); ++i) Sleep(100);
    if (bridge_.ready()) {
        pzlog::printf("connected to Java VM (%s)", bridge_.findGetCreatedJavaVMs() ? "JNI_GetCreatedJavaVMs" : "?");
    } else {
        pzlog::printf("WARNING: Java VM (jvm.dll) not found - the panel will show status only");
    }

    if (!overlay_.buildFont()) pzlog::printf("ERROR: font atlas creation failed - nothing will be drawn");

    settings::buildPath(module, cfgPath_, MAX_PATH);
    settings::load(menu_, cfgPath_);

    // Хуки ставятся в самом конце: как только они включены, начинается вызов frame().
    ready_.store(false);
    if (hooks::installSwapHooks([](HDC hdc) { App::instance().frame(hdc); }) && overlay_.fontReady()) {
        ready_.store(true);
        pzlog::printf("ready: %s (Insert opens the menu)", kVersion);
    } else {
        pzlog::printf("ERROR: initialization incomplete, overlay disabled");
    }
}

void App::saveSettings() { settings::save(menu_, cfgPath_); }

// Кнопка «Выгрузить DLL». Поток отрисовки сейчас находится внутри нашего кода меню,
// поэтому настоящая выгрузка происходит в отдельном потоке: он дожидается, пока поток
// отрисовки выйдет из хука, снимает хуки и освобождает DLL функцией
// FreeLibraryAndExitThread (штатный способ выгрузить самого себя; после этого инжектор
// может загрузить DLL снова).
void App::startEject() {
    if (module_ == nullptr || ejectThread_ != nullptr) return;  // нечего выгружать / уже выгружается
    // Освещение выключить до выгрузки: иначе в клетке игрока останется наш личный источник
    // света, а в климате — наши слои, и снять их будет уже некому. Сама галочка в настройках
    // остаётся включённой: после повторной инъекции освещение включится снова.
    if (fullBright_.enabled()) {
        char note[96];
        fullBright_.setEnabled(bridge_, false, note, sizeof(note));
        pzlog::printf("climate: lighting switched off before the DLL is unloaded");
    }
    saveSettings();  // DLL вот-вот исчезнет — настройки нужно успеть записать
    menu_.flash(true, u8"Выгружаю DLL...");
    pzlog::printf("menu: eject requested (hooks are being removed)");
    ready_.store(false);  // с этого момента frame() сразу возвращается, ничего не рисуется
    ejectThread_ = CreateThread(nullptr, 0, ejectProc, this, 0, nullptr);
    if (ejectThread_ == nullptr) {
        ready_.store(true);  // поток создать не удалось: продолжаем работать
        pzlog::printf("ERROR: eject thread did not start (code %lu), staying loaded", GetLastError());
    }
}

// Тело потока деинжекта. После FreeLibraryAndExitThread код дальше не выполняется.
DWORD WINAPI App::ejectProc(LPVOID param) {
    auto* app = static_cast<App*>(param);
    hooks::uninstallSwapHooks();  // ждёт, пока ни один поток не выполняет код хуков
    pzlog::printf("unloaded: hooks removed, the DLL frees itself now");
    pzlog::close();
    FreeLibraryAndExitThread(app->module_, 0);  // не возвращает управление
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Действия меню (поток отрисовки)
// ---------------------------------------------------------------------------------------------

// Выполнить то, по чему кликнули в меню. Само меню (Menu::click) уже переключило
// вкладку или галочку; здесь остаётся то, что требует обращения к игре или к системе.
//
// КАК ДОБАВИТЬ СЮДА НОВУЮ КНОПКУ: добавь case MenuAction::ТвояКнопка и вызови в нём
// метод нужного модуля (например stats_.heal(...)), обернув через run(...), — тогда
// результат появится в строке сообщения меню и в журнале.
void App::applyMenuAction(MenuAction action) {
    char note[128];  // текст результата для строки сообщения внизу меню
    switch (action) {
        case MenuAction::ToggleTrackMap:  // эти четыре чекбокса влияют только на отрисовку,
        case MenuAction::ToggleArrows:    // которая каждый кадр читает menu_, поэтому
        case MenuAction::TogglePanel:     // достаточно сохранить настройки
        case MenuAction::ToggleStale:
            saveSettings();
            return;
        case MenuAction::EjectDll:  // «О проекте»: выгрузить DLL
            startEject();
            return;
        case MenuAction::ToggleFullBright: {  // SAFE: освещение
            const bool on = menu_.isOn(MenuAction::ToggleFullBright);
            const ClimateResult r = fullBright_.setEnabled(bridge_, on, note, sizeof(note));
            menu_.flash(r == ClimateResult::Ok, note);
            if (r != ClimateResult::Ok) menu_.setToggle(MenuAction::ToggleFullBright, false);  // не вышло — снять галочку
            pzlog::printf("menu: full bright %s -> %s (%s)", on ? "on" : "off", r == ClimateResult::Ok ? "ok" : "failed",
                          fullBright_.pathNote());
            saveSettings();
            return;
        }
        default:
            break;
    }
    // Чекбоксы UNSAFE: применяем один раз, дальше игра решает сама, принять ли чит.
    if (const CheatDef* def = cheatByAction(action); def != nullptr) {
        const bool on = menu_.isOn(action);
        cheatSync_.noteUserClick(action);
        const CheatOutcome r = cheats_.set(bridge_, *def, on, note, sizeof(note));
        if (r == CheatOutcome::Rejected || r == CheatOutcome::Unavailable) menu_.setToggle(action, false);  // игра отказала
        menu_.flash(r == CheatOutcome::Ok, note);
        saveSettings();
        return;
    }
    // Помощник для всех кнопок вида «вызвать метод модуля и показать результат».
    auto run = [&](ActionResult r, const char* what) {
        menu_.flash(r == ActionResult::Ok, note);
        pzlog::printf("menu: %s -> %s (%s)", what, r == ActionResult::Ok ? "ok" : "failed", note);
    };
    switch (action) {
        case MenuAction::SkillSelect:      // выбор в списке навыков уже сделан самим меню
        case MenuAction::SkillScrollUp:    // прокрутка списка — тоже
        case MenuAction::SkillScrollDown:
        case MenuAction::ItemPrev:         // листание предметов меню сделало само
        case MenuAction::ItemNext:
            return;
        case MenuAction::SkillMinus:       // выбранный навык -1
            run(perks_.perkChange(bridge_, menu_.skillSel, -1, note, sizeof(note)), "skill-");
            return;
        case MenuAction::SkillPlus:        // выбранный навык +1
            run(perks_.perkChange(bridge_, menu_.skillSel, +1, note, sizeof(note)), "skill+");
            return;
        case MenuAction::ItemGive:         // выдать предмет из строки: x1 или x10
        case MenuAction::ItemGive10: {
            const int row = menu_.itemPickRow();
            if (row < 0 || row >= itemWindowCount_) return;
            const int count = action == MenuAction::ItemGive10 ? 10 : 1;
            const bool ok = catalog_.give(bridge_, itemWindow_[row].fullName, count, note, sizeof(note));
            menu_.flash(ok, note);
            pzlog::printf("menu: give %s -> %s", itemWindow_[row].fullName, ok ? "ok" : "failed");
            return;
        }
        case MenuAction::Heal: run(stats_.heal(bridge_, note, sizeof(note)), "heal"); return;            // вылечить
        case MenuAction::Rest: run(stats_.rest(bridge_, note, sizeof(note)), "rest"); return;            // отдохнуть
        case MenuAction::Feed: run(stats_.feed(bridge_, note, sizeof(note)), "feed"); return;            // накормить
        case MenuAction::RepairHand: run(weapon_.repair(bridge_, note, sizeof(note)), "repair"); return;  // починить в руке
        case MenuAction::RefillMag: run(weapon_.refillMagazine(bridge_, note, sizeof(note)), "refill"); return;  // заправить магазин
        case MenuAction::MaxAmmo: run(weapon_.setMaxAmmo(bridge_, 999, note, sizeof(note)), "maxammo"); return;  // 999 патронов
        case MenuAction::NoRecoil: run(weapon_.setDelay(bridge_, "setRecoilDelay", 0.0f, note, sizeof(note)), "recoil"); return;  // без задержки отдачи
        case MenuAction::NoMelee: run(weapon_.setDelay(bridge_, "setMeleeDelay", 0.0f, note, sizeof(note)), "melee"); return;    // без задержки удара
        case MenuAction::PerksUp: run(perks_.perksAll(bridge_, 1, 1, note, sizeof(note)), "perks+"); return;       // все навыки +1
        case MenuAction::PerksDown: run(perks_.perksAll(bridge_, -1, 1, note, sizeof(note)), "perks-"); return;    // все навыки -1
        case MenuAction::PerksMax: run(perks_.perksAll(bridge_, 1, 10, note, sizeof(note)), "perks max"); return;  // все навыки до максимума
        default: break;
    }
}

// Заново прогнать фильтр предметов (когда изменился запрос или прокрутка) и заполнить
// видимое окно itemWindow_ / itemNamePtrs_.
void App::refreshItems() {
    int total = 0;
    int n = catalog_.search(menu_.itemSearch, menu_.itemScroll, itemWindow_, MenuListCtx::kItemsVisible, total);
    itemTotal_ = total;
    const int visible = MenuListCtx::kItemsVisible;
    const int maxScroll = total > visible ? total - visible : 0;
    if (menu_.itemScroll > maxScroll) {  // например, запрос стал короче и совпадений меньше
        menu_.itemScroll = maxScroll;
        n = catalog_.search(menu_.itemSearch, menu_.itemScroll, itemWindow_, visible, total);
        itemTotal_ = total;
    }
    snprintf(lastItemQuery_, sizeof(lastItemQuery_), "%s", menu_.itemSearch);  // запомнить, по чему отфильтровали
    lastItemScroll_ = menu_.itemScroll;
    itemWindowCount_ = n;
    for (int i = 0; i < n && i < MenuListCtx::kItemsVisible; ++i) itemNamePtrs_[i] = itemWindow_[i].display;
}

// Заполнить динамическое содержимое меню на этот кадр: названия навыков для
// выпадающего списка и окно списка предметов.
void App::buildMenuCtx(OverlayStatus status) {
    menuCtx_ = MenuListCtx();
    menuCtx_.itemCount = 0;  // по умолчанию строки предметов не рисуются
    // Вкладка UNSAFE / Навыки.
    if (menu_.tab == 3 && menu_.subTab == 3) {
        if (perkCount_ == 0 && status == OverlayStatus::Ok) {  // названия ещё не загружали
            perkCount_ = perks_.perkNames(bridge_, perkNames_, 64);
            for (int i = 0; i < perkCount_; ++i) perkNamePtrs_[i] = perkNames_[i];
            if (perkCount_ > 0) pzlog::printf("menu: %d perks loaded for the dropdown", perkCount_);
        }
        menuCtx_.skillNames = perkNamePtrs_;
        menuCtx_.skillCount = perkCount_;
        menuCtx_.skillOpen = menu_.skillOpen;
        if (perkCount_ > 0 && (menu_.skillSel < 0 || menu_.skillSel >= perkCount_)) menu_.skillSel = 0;
        static char skillLabel[96];  // «Навык: <имя> ▾»; живёт до следующего кадра
        const char* name = (perkCount_ > 0 && perkNames_[menu_.skillSel][0] != '\0') ? perkNames_[menu_.skillSel] : "?";
        snprintf(skillLabel, sizeof(skillLabel), u8"Навык: %s ▾", name);
        menuCtx_.skillLabel = skillLabel;
    }
    // Вкладка «Предметы».
    if (menu_.tab == 4 && status == OverlayStatus::Ok) {
        if (!catalog_.ready() && !catalog_.ensure(bridge_)) return;  // каталог ещё грузится — попробуем в следующем кадре
        if (strcmp(lastItemQuery_, menu_.itemSearch) != 0 || menu_.itemScroll != lastItemScroll_) refreshItems();
        if (itemWindowCount_ < 0) itemWindowCount_ = 0;
        if (itemWindowCount_ > MenuListCtx::kItemsVisible) itemWindowCount_ = MenuListCtx::kItemsVisible;
        menuCtx_.itemNames = itemNamePtrs_;
        menuCtx_.itemCount = itemWindowCount_;
        menuCtx_.itemTotal = itemTotal_;
        menuCtx_.itemFirst = menu_.itemScroll;
        menuCtx_.catalogCount = catalog_.count();
    }
}

// ---------------------------------------------------------------------------------------------
// Кадр (поток отрисовки)
// ---------------------------------------------------------------------------------------------

// Insert: открыть или закрыть меню.
void App::toggleMenu() {
    menu_.open = !menu_.open;
    dragging_ = false;
    pzlog::printf("menu: %s", menu_.open ? "open" : "closed");
    logMenuGeometry_ = true;  // при каждом открытии записать в журнал размер области игры
}

// Обработка мыши и клавиатуры меню за этот кадр: набор в поиске, перетаскивание
// окна за заголовок, клики по строкам.
void App::handleMenuInput(const InputState& in) {
    if (!menu_.open) {
        dragging_ = false;
        return;
    }
    // Набор текста в поиске предметов: только на вкладке «Предметы» и только пока окно
    // игры в фокусе.
    if (menu_.tab == 4 && in.gameFocused) typeMenuSearch(menu_);

    if (in.mouseX < 0.0f || in.clientW <= 0) {  // курсор неизвестен — нечего обрабатывать
        dragging_ = false;
        return;
    }
    const MenuLayout L = menuLayout(in.clientW, in.clientH, menu_.tab, menu_.subTab, menu_.posX, menu_.posY, &menuCtx_);
    if (in.lmbPressed && menuRectHit(L.titleBar, in.mouseX, in.mouseY)) {
        // Нажатие на заголовке — это начало перетаскивания, а не клик.
        dragging_ = true;
        // Запоминаем смещение от того места, где окно реально нарисовано (posX/posY могут
        // ещё быть признаком «-1 = позиция по умолчанию»), чтобы окно не прыгнуло.
        dragOffX_ = in.mouseX - L.window.x;
        dragOffY_ = in.mouseY - L.window.y;
    } else if (dragging_) {
        if (in.lmbDown) {  // кнопка всё ещё держится — двигаем окно за курсором
            menu_.dragTo(in.clientW, in.clientH, in.mouseX - dragOffX_, in.mouseY - dragOffY_);
        } else {
            dragging_ = false;
            saveSettings();  // запомнить, где оставили меню
        }
    } else if (in.lmbPressed) {
        // Обычный клик. menuCtx_ здесь ещё с прошлого кадра — то есть ровно то, что было
        // нарисовано и по чему кликает пользователь (строки списка навыков, предметы).
        const MenuAction action = menu_.click(in.clientW, in.clientH, in.mouseX, in.mouseY, &menuCtx_);
        static int clickLogs = 0;
        if (clickLogs < 8 && action != MenuAction::None) {  // в журнал пишем только первые клики
            ++clickLogs;
            pzlog::printf("menu: click at %.0f,%.0f (client %dx%d) = action %d", in.mouseX, in.mouseY, in.clientW,
                          in.clientH, static_cast<int>(action));
        }
        if (action != MenuAction::None) applyMenuAction(action);
    }
}

// Один кадр. Только для MSVC: непойманное нарушение доступа внутри оверлея не должно
// ронять игру — вместо этого кадр просто не рисуется. (В MinGW нет __try; код
// написан аккуратно и рассчитан на это.)
void App::frame(HDC hdc) {
    if (!ready_) return;  // ещё не инициализировались или уже выгружаемся
    const InputState in = pollInput(hdc);
#ifdef _MSC_VER
    __try {
        frameImpl(in);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        static volatile LONG reported = 0;
        if (InterlockedCompareExchange(&reported, 1, 0) == 0) {
            pzlog::printf("ERROR: exception 0x%08lX in overlay, overlay hidden", GetExceptionCode());
        }
    }
#else
    frameImpl(in);
#endif
}

// Содержимое кадра: ввод -> чтение данных игры -> сборка OverlayFrame -> отрисовка.
void App::frameImpl(const InputState& in) {
    if (in.insertPressed) toggleMenu();

    // F9: записать в журнал всё дерево интерфейса игры (диагностика ярлыков на карте).
    if (in.f9Pressed && in.hasGlContext) {
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        map_.dumpUIReport(bridge_, vp[2], vp[3]);
    }

    handleMenuInput(in);
    if (!in.hasGlContext || in.clientW <= 0) return;  // рисовать некуда
    const int clientW = in.clientW, clientH = in.clientH;
    if (!loggedGeometry_) {  // одна строка сразу после запуска: два размера
        loggedGeometry_ = true;
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        pzlog::printf("screen: window client %dx%d, game GL viewport %d,%d %dx%d", clientW, clientH, vp[0], vp[1], vp[2], vp[3]);
    }
    if (menu_.open && logMenuGeometry_) {
        logMenuGeometry_ = false;
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        pzlog::printf("menu: client %dx%d, game viewport %dx%d at %d,%d", clientW, clientH, vp[2], vp[3], vp[0], vp[1]);
    }

    // 1. Данные своего персонажа. Статус говорит, что показывать, если их нет
    //    (нет Java-машины, идёт загрузка, изменился класс игры и т.п.).
    PlayerInfo info;
    OverlayStatus status;
    const char* error = nullptr;
    if (!bridge_.ready()) {
        status = OverlayStatus::WaitingVM;
    } else if (bridge_.readPlayer(info)) {
        status = OverlayStatus::Ok;
    } else if (strstr(bridge_.lastError(), "no local player") != nullptr) {
        status = OverlayStatus::NoPlayer;  // главное меню / экран загрузки
    } else {
        status = OverlayStatus::Error;  // например, в обновлении игры переименовали класс
        error = bridge_.lastError();
    }

    // 2. Другие игроки и карта — только если включены ярлыки или стрелки.
    const bool trackOnMap = menu_.trackOnMap(), arrows = menu_.arrows(), panel = menu_.panel();
    // Список игроков нужен и для ярлыков на карте, и для стрелок.
    if (trackOnMap || arrows) players_.update(bridge_);
    map_.update(bridge_, players_, clientW, clientH, trackOnMap);

    // 3. Что нужно поддерживать каждый кадр, пока персонаж есть в мире.
    if (status == OverlayStatus::Ok) {
        cheatSync_.sync(cheats_, bridge_, menu_, GetTickCount64());
        // Освещение из сохранённых настроек: галочка могла остаться включённой с прошлого
        // запуска (или после выгрузки DLL) — тогда его нужно включить заново, один раз.
        if (!lightRestored_) {
            lightRestored_ = true;
            if (menu_.isOn(MenuAction::ToggleFullBright) && !fullBright_.enabled()) {
                char note[96];
                const ClimateResult r = fullBright_.setEnabled(bridge_, true, note, sizeof(note));
                if (r != ClimateResult::Ok) menu_.setToggle(MenuAction::ToggleFullBright, false);  // не вышло — снять галочку
                pzlog::printf("climate: saved setting \"full bright\" -> %s (%s)", r == ClimateResult::Ok ? "on" : "failed",
                              fullBright_.pathNote());
            }
        }
        if (fullBright_.needsPerFrame()) fullBright_.maintain(bridge_);  // освещение: повтор значений, источник света
    }

    // 4. Собираем «кадр» — все данные, которые увидит отрисовка (render/overlay.h).
    OverlayFrame frame;
    frame.info = &info;
    frame.status = status;
    frame.error = error;
    frame.drawPanel = panel;
    frame.showStale = menu_.staleLabels();  // запомненные позиции игроков, вышедших из зоны видимости
    if (trackOnMap) frame.map = &map_.state();
    if (arrows) {
        // Диагностика: для стрелок нужны ДРУГИЕ игроки в зоне отрисовки. Одна строка в
        // журнал при каждом изменении их числа или источника, чтобы «нет стрелок» можно
        // было объяснить по журналу.
        static int lastLive = -1;
        static char lastSource[32] = "";
        const int live = players_.list().liveRemote();
        if (live != lastLive || strcmp(lastSource, players_.source()) != 0) {
            lastLive = live;
            snprintf(lastSource, sizeof(lastSource), "%s", players_.source());
            pzlog::printf("arrows: %d other player(s) in range (players via %s), map %s", live, players_.source(),
                          map_.state().open ? "open - arrows hidden" : "closed - arrows shown");
        }
        if (status == OverlayStatus::Ok && !map_.state().open) frame.players = &players_.list();  // при открытой карте стрелки не рисуются
    }
    if (menu_.open) {
        frame.menu = &menu_;
        frame.dragging = dragging_;
        buildMenuCtx(status);
        frame.list = &menuCtx_;
        // Вкладка «Игрок» показывает живые числа.
        if (menu_.tab == 1 && status == OverlayStatus::Ok) {
            if (stats_.readStats(bridge_, statsBuf_)) frame.stats = &statsBuf_;
        }
        // Вкладка UNSAFE / Навыки: уровень выбранного навыка.
        if (menu_.tab == 3 && menu_.subTab == 3 && status == OverlayStatus::Ok) {
            int level = -1;
            if (perks_.readPerkLevel(bridge_, menu_.skillSel, level)) frame.perkLevel = level;
        }
        frame.aboutVersion = kVersion;  // «О проекте»: строка с названием и версией
    }
    frame.mouseX = in.mouseX;
    frame.mouseY = in.mouseY;
    // 5. Нарисовать всё поверх кадра игры.
    overlay_.render(clientW, clientH, frame);
}
