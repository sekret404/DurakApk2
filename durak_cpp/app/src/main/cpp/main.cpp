#include "engine.hpp"
#include "raylib.h"
#include "rlgl.h"
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>

using namespace durak;
static Font font;
static float W, H, U;   // U — 1% ширины экрана
static const Color GOLD_ = {51,144,236,255}, IVORY = {255,248,236,255}, FELT = {23,86,76,255};
static int theme = 0, face = 0;   // тема стола и лицо карт

struct Profile { int wins = 0, losses = 0, draws = 0, xp = 0; long long coins = 0; int gems = 0; };
// относительный путь: raylib на Android пишет во внутреннюю память приложения
static void saveProfile(const Profile& p, const Rules& r) {
    char buf[200];
    std::snprintf(buf, sizeof buf, "2 %d %d %d %d %d %d %d %d %lld %d", p.wins, p.losses, p.draws, p.xp,
                  r.deck, r.players, (int)r.transfer, r.level, p.coins, p.gems);
    SaveFileText("profile.txt", buf);
}
static void loadProfile(Profile& p, Rules& r) {
    char* t = LoadFileText("profile.txt");
    if (!t) return;
    Profile q; Rules n; int ver = 0, tr = 0;
    int got = std::sscanf(t, "%d %d %d %d %d %d %d %d %d %lld %d", &ver, &q.wins, &q.losses, &q.draws, &q.xp,
                    &n.deck, &n.players, &tr, &n.level, &q.coins, &q.gems);
    if (((ver == 1 && got == 9) || (ver == 2 && got == 11)) &&
        (n.deck == 24 || n.deck == 36 || n.deck == 52) && n.players >= 2 && n.players <= 6 &&
        n.level >= 0 && n.level <= 2) {
        n.transfer = tr != 0, p = q, r = n;
    }
    UnloadFileText(t);
}

// цены и шансы из оригинала; скины и премиум пока не выпадают
struct Drop { int weight; char type; int amount; };
struct Chest { const char* name; int price; std::vector<Drop> drops; };
static const std::vector<Chest> CHESTS = {
    {"Золотой", 20, {{50,'m',2000},{25,'m',5000},{17,'g',10},{6,'g',40}}},
    {"Розовый", 50, {{40,'m',8000},{25,'m',20000},{22,'g',25},{8,'g',100}}},
    {"Легендарный", 120, {{35,'m',30000},{25,'m',75000},{22,'g',60},{10,'g',220}}},
    {"Мифический", 300, {{35,'m',100000},{25,'m',250000},{20,'g',150},{10,'g',600}}},
    {"Алмазный", 700, {{30,'m',300000},{25,'m',750000},{20,'g',350},{12,'g',1400},{1,'m',5000000}}}};

// задания дня и счётчики для достижений
struct Extra { long long day = 0; int games = 0, wins = 0, bets = 0, streak = 0, best = 0, staked = 0, chests = 0; };
static void saveExtra(const Extra& e) {
    char b[160];
    std::snprintf(b, sizeof b, "%lld %d %d %d %d %d %d %d", e.day, e.games, e.wins, e.bets, e.streak, e.best, e.staked, e.chests);
    SaveFileText("extra.txt", b);
}
static void newDay(Extra& e) {   // сутки считаются по UTC
    long long today = (long long)time(nullptr) / 86400;
    if (today > e.day) e.day = today, e.games = e.wins = e.bets = 0;
}

static void text(const std::string& s, float x, float y, float size, Color c) {
    Vector2 m = MeasureTextEx(font, s.c_str(), size, 0);
    DrawTextEx(font, s.c_str(), {x - m.x / 2, y - m.y / 2}, size, 0, c);
}
static void panel(Rectangle r, Color c) { DrawRectangleRounded(r, std::min(1.0f, 8 * U / std::min(r.width, r.height)), 8, c); }
static bool tapped(Rectangle r) { return IsMouseButtonPressed(0) && CheckCollisionPointRec(GetMousePosition(), r); }
static bool button(const std::string& s, float x, float y, float w, bool primary = false) {
    Rectangle r{x - w / 2, y - 5 * U, w, 10 * U};
    bool down = IsMouseButtonDown(0) && CheckCollisionPointRec(GetMousePosition(), r);
    Rectangle v = down ? Rectangle{r.x + U, r.y + 0.4f * U, r.width - 2 * U, r.height - 0.8f * U} : r;
    panel(v, primary ? GOLD_ : Color{34,34,37,255});
    text(s, x, y, 4.2f * U, WHITE);
    return tapped(r);
}
// масти рисуем фигурами; вершины треугольников — против часовой стрелки
static void suit(int k, float x, float y, float s, Color c) {
    float r = s * 0.25f;
    if (k == 3) {            // бубны
        DrawTriangle({x, y - s / 2}, {x - s * 0.36f, y}, {x + s * 0.36f, y}, c);
        DrawTriangle({x - s * 0.36f, y}, {x, y + s / 2}, {x + s * 0.36f, y}, c);
    } else if (k == 1) {     // червы
        DrawCircleV({x - r * 0.9f, y - r * 0.5f}, r, c);
        DrawCircleV({x + r * 0.9f, y - r * 0.5f}, r, c);
        DrawTriangle({x - r * 1.85f, y - r * 0.2f}, {x, y + s / 2}, {x + r * 1.85f, y - r * 0.2f}, c);
    } else {
        if (k == 0) {        // пики
            DrawCircleV({x - r * 0.9f, y + r * 0.4f}, r, c);
            DrawCircleV({x + r * 0.9f, y + r * 0.4f}, r, c);
            DrawTriangle({x, y - s / 2}, {x - r * 1.85f, y + r * 0.2f}, {x + r * 1.85f, y + r * 0.2f}, c);
        } else {             // трефы
            DrawCircleV({x, y - r}, r, c);
            DrawCircleV({x - r, y + r * 0.5f}, r, c);
            DrawCircleV({x + r, y + r * 0.5f}, r, c);
        }
        DrawTriangle({x, y}, {x - r * 0.7f, y + s / 2}, {x + r * 0.7f, y + s / 2}, c);
    }
}
static int trumpSuit = -1;
static void cardFace(Card c, Rectangle r, bool dim = false) {
    static const char* ranks[] = {"2","3","4","5","6","7","8","9","10","В","Д","К","Т"};
    Color ink = suitOf(c) % 2 ? Color{217,40,74,255} : Color{33,21,61,255};
    Color low = dim ? Color{185,174,155,255} : Color{241,227,200,255};
    Color top = dim ? Color{196,196,196,255} : WHITE;
    float m = r.width * 0.09f;
    DrawRectangleRounded({r.x, r.y + m * 0.7f, r.width, r.height}, 0.2f, 8, Fade(BLACK, 0.3f));
    if (suitOf(c) == trumpSuit)
        DrawRectangleRounded({r.x - m / 3, r.y - m / 3, r.width + m / 1.5f, r.height + m / 1.5f}, 0.2f, 8, Color{255,180,84,255});
    DrawRectangleRounded(r, 0.2f, 8, low);
    DrawRectangleGradientV((int)(r.x + m), (int)(r.y + m / 2), (int)(r.width - 2 * m), (int)(r.height - m), top, low);
    text(ranks[rankOf(c)], r.x + r.width * 0.23f, r.y + r.height * 0.15f, r.height * 0.22f, ink);
    if (face == 0) {
        suit(suitOf(c), r.x + r.width * 0.23f, r.y + r.height * 0.33f, r.height * 0.13f, ink);
        suit(suitOf(c), r.x + r.width * 0.64f, r.y + r.height * 0.70f, r.height * 0.36f, ink);
    } else
        suit(suitOf(c), r.x + r.width / 2, r.y + r.height * 0.62f, r.height * 0.42f, ink);
}

struct Back { const char* name; int price; Color a, b; };
static const Back BACKS[] = {{"Классика", 0, {120,30,50,255}, {60,15,30,255}},
    {"Рубин", 15, {255,93,115,255}, {115,16,47,255}}, {"Изумруд", 30, {58,214,163,255}, {8,85,63,255}},
    {"Сапфир", 40, {74,168,255,255}, {11,42,107,255}}, {"Полночь", 50, {68,74,102,255}, {11,13,26,255}},
    {"Золото", 60, {255,211,122,255}, {138,90,18,255}}, {"Космос", 70, {255,78,205,255}, {24,8,59,255}},
    {"Бронза", 80, {246,166,100,255}, {92,38,12,255}}, {"Сияние", 90, {34,211,238,255}, {49,16,104,255}}};
static void cardBack(int k, Rectangle r) {
    DrawRectangleRounded(r, 0.2f, 8, Color{255,248,236,255});
    float m = r.width * 0.07f, w = r.width - 2 * m, h = r.height - 2 * m, x = r.x + m, y = r.y + m;
    DrawRectangleGradientV((int)x, (int)y, (int)w, (int)h, BACKS[k].a, BACKS[k].b);
    for (float d = w * 0.15f; d < w + h; d += w * 0.17f) {
        float x0 = std::max(0.0f, d - h), x1 = std::min(w, d);
        DrawLineEx({x + x0, y + d - x0}, {x + x1, y + d - x1}, w * 0.05f, Fade(WHITE, 0.14f));
    }
}
// объёмный вращающийся кубок: тень задаётся яркостью вертикальных полос
static void cup(float cx, float cy, float t, bool win) {
    float R = 17 * U, sx = win ? 0.45f + 0.55f * std::fabs(std::cos(t * 2)) : 1;
    Color base = win ? Color{255,190,60,255} : Color{140,140,150,255};
    auto shade = [&](float k) {
        return Color{(unsigned char)(base.r * k), (unsigned char)(base.g * k), (unsigned char)(base.b * k), 255};
    };
    for (int side = -1; side <= 1; side += 2)
        DrawRing({cx + side * R * sx, cy - R * 0.45f}, R * 0.25f, R * 0.38f, 0, 360, 32, shade(0.7f));
    for (int i = 0; i < 32; i++) {
        float j = -1 + (i + 0.5f) / 16, light = 1 - 0.55f * std::fabs(j - (win ? 0.6f * std::sin(t * 2) : -0.3f)) / 1.6f;
        DrawRectangleRec({cx + (j - 1.0f / 32) * R * sx, cy - R, R * sx / 16 + 1,
                          R * 1.4f * std::sqrt(1 - 0.85f * j * j)}, shade(light));
    }
    DrawRectangleRec({cx - R * 0.12f * sx, cy + R * 0.35f, R * 0.24f * sx, R * 0.6f}, shade(0.8f));
    DrawRectangleRounded({cx - R * 0.6f * sx, cy + R * 0.9f, R * 1.2f * sx, R * 0.28f}, 0.5f, 8, shade(0.9f));
    if (!win) {   // трещина растёт первую секунду
        Vector2 pt[] = {{cx, cy - R}, {cx - R * 0.25f, cy - R * 0.55f}, {cx + R * 0.15f, cy - R * 0.2f},
                        {cx - R * 0.2f, cy + R * 0.15f}, {cx + R * 0.05f, cy + R * 0.4f}};
        for (int i = 0; i < 4 && i < (int)(t * 5); i++) DrawLineEx(pt[i], pt[i + 1], U, BLACK);
    }
}

static const char* FRAMES[] = {"Без рамки", "Пламя", "Лёд", "Космос", "Сакура", "Неон"};
// частицы считаются из времени, поэтому их не нужно хранить
static void avatar(int frame, float cx, float cy) {
    float t = (float)GetTime(), R = 8 * U;
    DrawCircleV({cx, cy}, R, Color{35,35,45,255});
    suit(0, cx, cy, R * 1.1f, GOLD_);
    if (!frame) return;
    const Color col[] = {{255,120,30,255}, {150,225,255,255}, {190,140,255,255}, {255,160,200,255}, {80,255,200,255}};
    Color c = col[frame - 1];
    DrawRing({cx, cy}, R, R + 0.8f * U, 0, 360, 48, c);
    for (int i = 0; i < 18; i++) {
        float life = std::fmod(t * (0.5f + i % 4 * 0.12f) + i * 0.137f, 1.0f);
        float a = i * 0.349f + (frame == 3 ? t * 1.5f : frame == 5 ? t * 3 : 0);
        float d = R + U + (frame == 3 || frame == 5 ? std::sin(t * 3 + i) * U : life * 4 * U);
        float x = cx + std::cos(a) * d, y = cy + std::sin(a) * d;
        if (frame == 1) y -= life * 4 * U;               // искры вверх
        if (frame == 2 || frame == 4) y += life * 4 * U; // снег и лепестки вниз
        DrawCircleV({x, y}, U * (frame == 5 ? 0.6f : 1.1f * (1 - life) + 0.2f), c);
    }
}

static const Color CHEST_COL[] = {{251,191,36,255}, {244,114,182,255}, {251,146,60,255}, {192,132,252,255}, {103,232,249,255}};
// open: 0 — закрыт, 1 — крышка поднята
static void chestIcon(int i, float cx, float cy, float w, float open) {
    Color c = CHEST_COL[i], dark{(unsigned char)(c.r / 2), (unsigned char)(c.g / 2), (unsigned char)(c.b / 2), 255};
    if (open > 0) DrawCircleGradient((int)cx, (int)(cy - w * 0.1f), w * (0.4f + open * 0.6f), Fade(c, 0.8f), Fade(c, 0));
    DrawRectangleRounded({cx - w / 2, cy - w * 0.08f, w, w * 0.48f}, 0.2f, 8, dark);
    DrawRectangleRounded({cx - w / 2, cy - w * (0.36f + open * 0.35f), w, w * 0.3f}, 0.6f, 8, c);
    for (float k : {-0.3f, 0.3f}) DrawRectangleRec({cx + k * w - w * 0.04f, cy - w * 0.08f, w * 0.08f, w * 0.48f}, c);
    DrawCircleV({cx, cy + w * 0.06f}, w * 0.09f, WHITE);
}

#include "net.hpp"

int main() {
    SetConfigFlags(FLAG_VSYNC_HINT);
    InitWindow(0, 0, "durak");
    SetTargetFPS(60);
    std::vector<int> cp;
    for (int i = 32; i < 127; i++) cp.push_back(i);
    for (int i = 0x410; i <= 0x451; i++) cp.push_back(i);
    cp.push_back(0x2014);
    // системный шрифт читаем напрямую: загрузчик raylib ищет файлы только внутри приложения
    std::ifstream f("/system/fonts/Roboto-Regular.ttf", std::ios::binary);
    std::vector<char> ttf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    font = ttf.empty() ? GetFontDefault()
        : LoadFontFromMemory(".ttf", (const unsigned char*)ttf.data(), (int)ttf.size(), 96, cp.data(), (int)cp.size());
    Rules rules;
    Profile me;
    bool counted = false;
    int speed = 1, nameId = 0;
    loadProfile(me, rules);
    Net net;
    bool online = false;
    const char* banner = "";
    float bannerT = 9, burstT = 9, hold[52] = {};
    Vector2 burst{};
    int beaten = 0;
    const char* EMOTES[] = {"Привет!", "Удачи!", "Ха-ха!", "Ой!", "Хорошо сыграно"};
    const char* mySay = "", *botSay = "";
    float myT = 9, botT = 9;
    int emote = 0;
    int frame = 0;
    if (char* t = LoadFileText("frame.txt")) {
        std::sscanf(t, "%d", &frame);
        if (frame < 0 || frame > 5) frame = 0;
        UnloadFileText(t);
    }
    int back = 0, owned = 1;
    float overTime = 0;
    if (char* t = LoadFileText("skins.txt")) {
        std::sscanf(t, "%d %d", &back, &owned);
        if (back < 0 || back > 8) back = 0;
        UnloadFileText(t);
    }
    Extra ex;
    bool tasks = false;
    int page = 0;
    if (char* t = LoadFileText("extra.txt")) {
        std::sscanf(t, "%lld %d %d %d %d %d %d %d", &ex.day, &ex.games, &ex.wins, &ex.bets, &ex.streak, &ex.best, &ex.staked, &ex.chests);
        UnloadFileText(t);
    }
    if (char* t = LoadFileText("style.txt")) {
        std::sscanf(t, "%d %d %d %d", &theme, &face, &speed, &nameId);
        speed = speed >= 0 && speed < 3 ? speed : 1, nameId = nameId >= 0 && nameId < 5 ? nameId : 0;
        theme = theme >= 0 && theme < 3 ? theme : 0, face = face == 1;
        UnloadFileText(t);
    }
    bool shop = false, awards = false;
    int shopTab = 0, opened = -1;
    bool profile = false, confirmReset = false;
    const char* NAMES[] = {"Игрок", "Ас", "Козырь", "Шулер", "Мастер"};
    // 0 — без ставки; остальные значения из оригинала
    const long long BETS[] = {0, 100, 250, 500, 1000, 2500, 5000, 10000, 25000, 50000,
                              100000, 250000, 500000, 1000000, 2500000, 5000000, 10000000};
    int betId = 0;
    long long stake = 0;           // ставка текущей партии
    std::unique_ptr<Game> prev;   // партия до вашего последнего хода
    int hint_ = -1;                // -1 нет, -2 «взять/пас», иначе карта
    std::string prize;
    float prizeTime = 0;
    std::mt19937 luck(std::random_device{}());
    std::unique_ptr<Game> g;
    float wait = 0;
    float px[52] = {}, py[52] = {};   // где карта сейчас на экране
    bool live[52] = {};

    while (!WindowShouldClose()) {
        W = GetScreenWidth(), H = GetScreenHeight(), U = W / 100;
        BeginDrawing();
        const Color felts[] = {FELT, {28,42,84,255}, {92,28,44,255}};
        ClearBackground(g ? felts[theme] : BLACK);
        if (!g)
            for (int i = 0; i < 14; i++) {
                float t = (float)GetTime();
                suit(i % 4, std::fmod(i * 41.3f, 100.0f) * U + std::sin(t * 0.6f + i) * 3 * U,
                     H - std::fmod(t * (3 + i % 5) * U + i * 0.17f * H, H * 1.1f) + H * 0.05f,
                     (4 + i % 3 * 2) * U, Fade(WHITE, 0.07f));
            }
        if (online) {
            net.start();
            online = net.frame(W, H, U);
            for (auto& gift : net.gifts) {   // подарки от администратора
                me.coins += gift.value("money", 0LL), me.gems += gift.value("gem", 0);
                saveProfile(me, rules);
                net.send({{"type", "gack"}, {"ids", {gift.value("id", "")}}});
                net.info = "Получен подарок";
            }
            net.gifts.clear();
            EndDrawing();
            continue;
        }
        if (!g) {
            panel({0, H * 0.915f, W, H * 0.085f + 5 * U}, {22,22,24,255});
            const char* tabs[] = {"Игра", "Задания", "Награды", "Магазин", "Профиль"};
            int cur = tasks ? 1 : awards ? 2 : shop ? 3 : profile ? 4 : 0;
            for (int i = 0; i < 5; i++) {
                text(tabs[i], (10 + i * 20) * U, H * 0.955f, 3.4f * U, i == cur ? GOLD_ : Color{142,142,147,255});
                if (tapped({i * 20 * U, H * 0.915f, 20 * U, H * 0.085f}))
                    tasks = i == 1, awards = i == 2, shop = i == 3, profile = i == 4, confirmReset = false, page = 0, prize.clear();
            }
        }
        if (!g && profile) {
            const Color sec{22,22,24,255}, hint{142,142,147,255};
            auto saveStyle = [&] {
                char f[32];
                std::snprintf(f, sizeof f, "%d %d %d %d", theme, face, speed, nameId);
                SaveFileText("style.txt", f);
            };
            avatar(frame, W / 2, H * 0.11f);
            text(NAMES[nameId], W / 2, H * 0.19f, 6 * U, WHITE);
            int all = me.wins + me.losses + me.draws;
            panel({4 * U, H * 0.22f, 92 * U, H * 0.11f}, sec);
            text("Партий " + std::to_string(all) + "   Побед " + std::to_string(all ? me.wins * 100 / all : 0) + "%",
                 W / 2, H * 0.25f, 4.2f * U, WHITE);
            text("Лучшая серия " + std::to_string(ex.best) + "   Сундуков " + std::to_string(ex.chests),
                 W / 2, H * 0.30f, 3.8f * U, hint);
            const char* themes[] = {"изумруд", "сапфир", "рубин"};
            const char* speeds[] = {"медленно", "обычно", "быстро"};
            auto row = [&](const std::string& label, int i) { return button(label, W / 2, H * (0.385f + i * 0.07f), 90 * U); };
            if (row(std::string("Имя: ") + NAMES[nameId], 0)) nameId = (nameId + 1) % 5, saveStyle();
            if (row(std::string("Рамка: ") + FRAMES[frame], 1)) {
                frame = (frame + 1) % 6;
                char f[8];
                std::snprintf(f, sizeof f, "%d", frame);
                SaveFileText("frame.txt", f);
            }
            if (row(std::string("Стол: ") + themes[theme], 2)) theme = (theme + 1) % 3, saveStyle();
            if (row(face ? "Карты: минимал" : "Карты: классика", 3)) face = !face, saveStyle();
            if (row(std::string("Боты ходят: ") + speeds[speed], 4)) speed = (speed + 1) % 3, saveStyle();
            if (row(confirmReset ? "Точно? Нажмите ещё раз" : "Сбросить статистику", 6)) {
                if (confirmReset) {
                    me.wins = me.losses = me.draws = me.xp = 0;
                    ex.best = ex.streak = ex.staked = 0;
                    saveProfile(me, rules), saveExtra(ex);
                }
                confirmReset = !confirmReset;
            }
            EndDrawing();
            continue;
        }
        if (!g && shop) {
            const Color sec{22,22,24,255}, hint{142,142,147,255}, gold{255,180,84,255};
            text("Магазин", W / 2, H * 0.04f, 7 * U, WHITE);
            text(std::to_string(me.coins) + " монет   " + std::to_string(me.gems) + " кристаллов", W / 2, H * 0.08f, 4 * U, hint);
            if (opened >= 0) {   // открытие: тряска, затем крышка
                prizeTime += GetFrameTime();
                float shake = prizeTime < 0.8f ? std::sin(prizeTime * 45) * 2 * U * prizeTime : 0;
                float open = std::max(0.0f, std::min(1.0f, (prizeTime - 0.8f) * 3));
                chestIcon(opened, W / 2 + shake, H * 0.45f, 50 * U, open);
                if (open >= 1) text(prize, W / 2, H * 0.62f, 8 * U, gold);
                if (prizeTime > 1.4f && button("Забрать", W / 2, H * 0.76f, 60 * U, true)) opened = -1, prize.clear();
                EndDrawing();
                continue;
            }
            if (button("Сундуки", 27 * U, H * 0.135f, 44 * U, shopTab == 0)) shopTab = 0;
            if (button("Рубашки", 73 * U, H * 0.135f, 44 * U, shopTab == 1)) shopTab = 1;
            if (shopTab == 0) {
                for (int i = 0; i < 5; i++) {
                    Rectangle r{(i % 2 ? 52 : 4) * U, H * (0.18f + i / 2 * 0.215f), 44 * U, H * 0.20f};
                    panel(r, sec);
                    float cx = r.x + r.width / 2;
                    chestIcon(i, cx, r.y + r.height * 0.40f, 22 * U, 0);
                    text(CHESTS[i].name, cx, r.y + r.height * 0.70f, 4.2f * U, WHITE);
                    text(std::to_string(CHESTS[i].price) + " крист.", cx, r.y + r.height * 0.87f, 3.8f * U,
                         me.gems >= CHESTS[i].price ? gold : hint);
                    if (!tapped(r) || me.gems < CHESTS[i].price) continue;
                    std::vector<int> w;
                    for (auto& d : CHESTS[i].drops) w.push_back(d.weight);
                    const Drop& d = CHESTS[i].drops[std::discrete_distribution<int>(w.begin(), w.end())(luck)];
                    me.gems -= CHESTS[i].price, ex.chests++, saveExtra(ex);
                    if (d.type == 'm') me.coins += d.amount; else me.gems += d.amount;
                    prize = "+" + std::to_string(d.amount) + (d.type == 'm' ? " монет" : " кристаллов");
                    opened = i, prizeTime = 0;
                    saveProfile(me, rules);
                }
                Rectangle r{52 * U, H * 0.61f, 44 * U, H * 0.20f};
                panel(r, sec);
                text("Обмен", 74 * U, H * 0.655f, 4.5f * U, WHITE);
                text("5000 монет", 74 * U, H * 0.71f, 4 * U, me.coins >= 5000 ? gold : hint);
                text("= 1 кристалл", 74 * U, H * 0.75f, 4 * U, hint);
                if (tapped(r) && me.coins >= 5000) me.coins -= 5000, me.gems++, saveProfile(me, rules);
            } else
                for (int i = 0; i < 9; i++) {
                    Rectangle r{(4 + i % 3 * 31.5f) * U, H * (0.18f + i / 3 * 0.24f), 29 * U, H * 0.225f};
                    panel(r, i == back ? Color{30,70,110,255} : sec);
                    float cx = r.x + r.width / 2;
                    cardBack(i, {cx - 8 * U, r.y + r.height * 0.06f, 16 * U, 23 * U});
                    bool mineSkin = !BACKS[i].price || (owned & (1 << i));
                    text(BACKS[i].name, cx, r.y + r.height * 0.74f, 3.6f * U, WHITE);
                    text(i == back ? std::string("выбрана") : mineSkin ? std::string("выбрать")
                         : std::to_string(BACKS[i].price) + " крист.", cx, r.y + r.height * 0.89f, 3.3f * U, hint);
                    if (!tapped(r)) continue;
                    if (!mineSkin) {
                        if (me.gems < BACKS[i].price) continue;
                        me.gems -= BACKS[i].price, owned |= 1 << i, saveProfile(me, rules);
                    }
                    back = i;
                    char f[32];
                    std::snprintf(f, sizeof f, "%d %d", back, owned);
                    SaveFileText("skins.txt", f);
                }
            EndDrawing();
            continue;
        }
        if (!g && awards) {
            // считаются из статистики, поэтому отдельно не сохраняются
            struct Goal { const char* name; long long have, need; };
            const long long all = me.wins + me.losses + me.draws, lvl = me.xp / 100 + 1;
            const Goal goals[] = {
                {"Первая победа", me.wins, 1}, {"10 побед", me.wins, 10}, {"50 побед", me.wins, 50},
                {"100 побед", me.wins, 100}, {"500 побед", me.wins, 500}, {"10 партий", all, 10},
                {"100 партий", all, 100}, {"500 партий", all, 500}, {"Первая ничья", me.draws, 1},
                {"10 ничьих", me.draws, 10}, {"Уровень 5", lvl, 5}, {"Уровень 10", lvl, 10},
                {"Уровень 25", lvl, 25}, {"Уровень 50", lvl, 50}, {"3 победы подряд", ex.best, 3},
                {"5 побед подряд", ex.best, 5}, {"10 побед подряд", ex.best, 10},
                {"Победа со ставкой", ex.staked, 1}, {"25 побед со ставкой", ex.staked, 25},
                {"Первый сундук", ex.chests, 1}, {"20 сундуков", ex.chests, 20},
                {"100 000 монет", me.coins, 100000}, {"1 000 000 монет", me.coins, 1000000},
                {"100 кристаллов", me.gems, 100}};
            const int count = sizeof goals / sizeof goals[0], pages = (count + 7) / 8;
            text("ДОСТИЖЕНИЯ", W / 2, H * 0.10f, 8 * U, GOLD_);
            for (int i = page * 8; i < std::min(count, page * 8 + 8); i++) {
                const Goal& q = goals[i];
                bool done = q.have >= q.need;
                text(std::string(q.name) + (done ? " — получено" :
                     "  " + std::to_string(q.have) + "/" + std::to_string(q.need)),
                     W / 2, H * (0.19f + (i % 8) * 0.07f), 4.5f * U, done ? GOLD_ : IVORY);
            }
            if (button("Ещё " + std::to_string(page + 1) + "/" + std::to_string(pages), W / 2, H * 0.79f, 50 * U))
                page = (page + 1) % pages;
            if (button("Назад", W / 2, H * 0.88f, 50 * U)) awards = false;
            EndDrawing();
            continue;
        }
        if (!g && tasks) {
            newDay(ex);
            text("ЗАДАНИЯ ДНЯ", W / 2, H * 0.12f, 8 * U, GOLD_);
            auto row = [&](const char* name, int have, int need, const char* prize, float y) {
                text(std::string(name) + "  " + std::to_string(std::min(have, need)) + "/" + std::to_string(need),
                     W / 2, H * y, 5 * U, have >= need ? GOLD_ : IVORY);
                text(have >= need ? "выполнено" : prize, W / 2, H * (y + 0.04f), 4 * U, IVORY);
            };
            row("Сыграть 3 партии", ex.games, 3, "500 монет", 0.28f);
            row("Победить 2 раза", ex.wins, 2, "1000 монет", 0.44f);
            row("Выиграть со ставкой", ex.bets, 1, "1 кристалл", 0.60f);
            if (button("Назад", W / 2, H * 0.88f, 50 * U)) tasks = false;
            EndDrawing();
            continue;
        }
        if (!g) {
            const Color sec{22,22,24,255}, hint{142,142,147,255};
            panel({0, -5 * U, W, H * 0.075f + 5 * U}, sec);
            text("Игра", 14 * U, H * 0.04f, 6 * U, WHITE);
            text(std::to_string(me.coins) + " мон.  " + std::to_string(me.gems) + " крист.", W * 0.68f, H * 0.04f, 4 * U, WHITE);

            panel({4 * U, H * 0.09f, 92 * U, H * 0.22f}, sec);
            avatar(frame, 22 * U, H * 0.18f);
            if (tapped({4 * U, H * 0.09f, 92 * U, H * 0.22f})) profile = true;
            text(NAMES[nameId], 22 * U, H * 0.27f, 3.2f * U, hint);
            text("Уровень " + std::to_string(me.xp / 100 + 1), W * 0.64f, H * 0.15f, 7 * U, WHITE);
            panel({40 * U, H * 0.20f, 48 * U, 2.4f * U}, {45,45,50,255});
            if (me.xp % 100) panel({40 * U, H * 0.20f, 48 * U * (me.xp % 100) / 100, 2.4f * U}, GOLD_);
            text(std::to_string(me.xp % 100) + " / 100 опыта", W * 0.64f, H * 0.24f, 3.5f * U, hint);

            const char* caption[] = {"победы", "поражения", "ничьи"};
            const int value[] = {me.wins, me.losses, me.draws};
            for (int i = 0; i < 3; i++) {
                panel({(4 + i * 31.5f) * U, H * 0.325f, 29 * U, H * 0.085f}, sec);
                text(std::to_string(value[i]), (18.5f + i * 31.5f) * U, H * 0.355f, 6 * U, WHITE);
                text(caption[i], (18.5f + i * 31.5f) * U, H * 0.39f, 3.2f * U, hint);
            }

            int maxP = rules.deck == 24 ? 4 : 6;
            rules.players = std::min(rules.players, maxP);
            if (button("Колода: " + std::to_string(rules.deck), 27 * U, H * 0.465f, 44 * U))
                rules.deck = rules.deck == 24 ? 36 : rules.deck == 36 ? 52 : 24;
            if (button("Игроков: " + std::to_string(rules.players), 73 * U, H * 0.465f, 44 * U))
                rules.players = rules.players >= maxP ? 2 : rules.players + 1;
            if (button(rules.transfer ? "Переводной" : "Подкидной", 27 * U, H * 0.535f, 44 * U))
                rules.transfer = !rules.transfer;
            const char* lv[] = {"лёгкий", "обычный", "сложный"};
            if (button(std::string("Бот: ") + lv[rules.level], 73 * U, H * 0.535f, 44 * U))
                rules.level = (rules.level + 1) % 3;
            if (BETS[betId] > me.coins) betId = 0;
            if (button(betId ? "Ставка: " + std::to_string(BETS[betId]) : std::string("Без ставки"), W / 2, H * 0.605f, 90 * U)) {
                betId = (betId + 1) % (int)(sizeof BETS / sizeof BETS[0]);
                if (BETS[betId] > me.coins) betId = 0;
            }
            if (button("Игра с друзьями", W / 2, H * 0.70f, 90 * U)) online = true;
            if (button("Играть", W / 2, H * 0.80f, 90 * U, true))
                stake = BETS[betId], me.coins -= stake, saveProfile(me, rules), counted = false,
                g = std::make_unique<Game>(rules, (unsigned)time(nullptr)), wait = 0,
                std::fill(live, live + 52, false), myT = botT = 9, bannerT = burstT = 9, beaten = 0, prev.reset(), hint_ = -1;
            EndDrawing();
            continue;
        }
        if (g->over && !counted) {   // один раз за партию
            if (g->loser == 0) me.losses++, me.xp += 10;
            else if (g->loser < 0) me.draws++, me.xp += 20, me.coins += stake;
            else me.wins++, me.xp += 50, me.coins += stake ? 2 * stake : 500, me.gems++;
            newDay(ex);
            bool won = g->loser > 0;
            ex.games++;
            if (ex.games == 3) me.coins += 500;          // награды выдаются сразу
            ex.streak = won ? ex.streak + 1 : 0;
            ex.best = std::max(ex.best, ex.streak);
            if (won) {
                if (++ex.wins == 2) me.coins += 1000;
                if (stake) {
                    ex.staked++;
                    if (++ex.bets == 1) me.gems++;
                }
            }
            saveExtra(ex);
            counted = true;
            saveProfile(me, rules);
        }
        auto a = g->actors();
        bool mine = std::find(a.begin(), a.end(), 0) != a.end();
        int botId = -1;
        for (int p : a) if (p) { botId = p; break; }
        wait += GetFrameTime();
        if (!g->over) {
            if (a.empty()) { if (wait > 1.2f) banner = g->take ? "Беру!" : "Бито!", bannerT = 0, g->endRound(), wait = 0; }
            else if (botId >= 0 && wait > (mine ? 3.0f : speed == 0 ? 1.6f : speed == 1 ? 0.9f : 0.45f)) g->bot(botId), wait = 0, hint_ = -1;
        }
        DrawCircleGradient((int)(W / 2), (int)(H * 0.45f), H * 0.5f, Fade(WHITE, 0.12f), Fade(BLACK, 0.25f));
        const char* names[] = {"Лис", "Марго", "Барон", "Соня", "Граф"};
        int foes = (int)g->h.size() - 1;
        for (int p = 1; p <= foes; p++) {
            float x = W * (p - 0.5f) / foes, y = H * 0.035f, half = std::min(14 * U, 48 * U / foes);
            panel({x - half, y, 2 * half, H * 0.13f}, p == g->def ? Color{51,144,236,110} : Color{0,0,0,90});
            text(names[p - 1], x, y + H * 0.025f, std::min(4 * U, half * 0.45f), WHITE);
            int n = std::min((int)g->h[p].size(), 7);
            for (int i = 0; i < n; i++)
                cardBack(back, {x + (i - n / 2.0f) * half * 0.2f, y + H * 0.048f, half * 0.45f, half * 0.65f});
            text(std::to_string(g->h[p].size()), x, y + H * 0.11f, 4 * U, WHITE);
        }
        trumpSuit = g->trump;
        if (!g->d.empty()) {   // козырь лежит боком под колодой
            Card tc = g->d[0];
            rlPushMatrix();
            rlTranslatef(17 * U, H * 0.27f, 0);
            rlRotatef(90, 0, 0, 1);
            cardFace(tc, {-7 * U, -10 * U, 14 * U, 20 * U});
            rlPopMatrix();
            if (g->d.size() > 1) cardBack(back, {4 * U, H * 0.27f - 10 * U, 14 * U, 20 * U});
        } else suit(g->trump, 12 * U, H * 0.27f, 10 * U, g->trump % 2 ? RED : BLACK);
        text(std::to_string(g->d.size()), 34 * U, H * 0.27f, 5 * U, WHITE);
        float cw = 18 * U, ch = 26 * U;
        float k = 1 - std::exp(-12 * std::min(GetFrameTime(), 0.05f));
        bool used[52] = {};
        // карта плавно летит к цели; новая появляется в точке (sx, sy)
        auto fly = [&](Card c, Rectangle t, float sx, float sy, bool dim) {
            if (!live[c]) px[c] = sx, py[c] = sy, live[c] = true;
            px[c] += (t.x - px[c]) * k, py[c] += (t.y - py[c]) * k;
            used[c] = true;
            cardFace(c, {px[c], py[c], t.width, t.height}, dim);
        };
        for (int i = 0; i < (int)g->table.size(); i++) {
            float x = 8 * U + (i % 3) * 30 * U, y = H * 0.35f + (i / 3) * (ch + 8 * U);
            fly(g->table[i].a, {x, y, cw, ch}, W / 2, -ch, false);
            if (g->table[i].d) fly(*g->table[i].d, {x + 6 * U, y + 6 * U, cw, ch}, W / 2, -ch, false);
        }
        auto& hand = g->h[0];
        const int nh = (int)hand.size();
        const float hw = 20 * U, hh = 29 * U, step = nh > 1 ? std::min(14 * U, (94 * U - hw) / (nh - 1)) : 0;
        auto handRect = [&](int i) {
            float off = i - (nh - 1) / 2.0f, rel = nh > 1 ? off / ((nh - 1) / 2.0f) : 0;
            return Rectangle{W / 2 + off * step - hw / 2, H - hh - 7 * U + rel * rel * 4 * U, hw, hh};
        };
        for (int i = 0; i < nh; i++) {
            Card c = hand[i];
            Rectangle t = handRect(i);
            if (!live[c]) px[c] = 4 * U, py[c] = H * 0.25f, live[c] = true, hold[c] = i * 0.09f;
            if (hold[c] > 0) { hold[c] -= GetFrameTime(), used[c] = true; continue; }
            px[c] += (t.x - px[c]) * k, py[c] += (t.y - py[c]) * k, used[c] = true;
            rlPushMatrix();
            float lift = mine && IsMouseButtonDown(0) && CheckCollisionPointRec(GetMousePosition(), t) ? 3 * U : 0;
            rlTranslatef(px[c] + hw / 2, py[c] + hh / 2 - lift, 0);
            rlRotatef((i - (nh - 1) / 2.0f) * std::min(4.0f, 30.0f / std::max(nh, 1)), 0, 0, 1);
            cardFace(c, {-hw / 2, -hh / 2, hw, hh}, !mine);
            rlPopMatrix();
        }
        // ушедшие карты: к боту (если он взял) или вправо в отбой
        for (int c = 0; c < 52; c++) {
            if (!live[c] || used[c]) continue;
            bool toBot = false;
            for (int p = 1; p < (int)g->h.size(); p++)
                toBot |= std::find(g->h[p].begin(), g->h[p].end(), c) != g->h[p].end();
            float tx = toBot ? W / 2 : W + cw, ty = toBot ? -ch : H * 0.40f;
            px[c] += (tx - px[c]) * k, py[c] += (ty - py[c]) * k;
            if (std::fabs(tx - px[c]) + std::fabs(ty - py[c]) < 3 * U) live[c] = false;
            else cardFace(c, {px[c], py[c], cw, ch});
        }
        // касание: берём верхнюю карту, чтобы ряды не срабатывали дважды
        static bool transferMode = false;
        if (mine && IsMouseButtonPressed(0))
            for (int i = nh - 1; i >= 0; i--) {
                if (CheckCollisionPointRec(GetMousePosition(), handRect(i))) {
                    Game before = *g;
                    if (g->play(0, hand[i], transferMode))
                        wait = 0, transferMode = false, hint_ = -1, prev = std::make_unique<Game>(before);
                    break;
                }
            }
        float by = H * 0.72f;
        if (mine && !g->table.empty() && button(g->def == 0 ? "Беру" : g->take ? "Пас" : "Бито", W * 0.75f, by, 40 * U))
        {
            Game before = *g;
            if (g->pass(0)) wait = 0, hint_ = -1, prev = std::make_unique<Game>(before);
        }
        if (mine && g->def == 0 && std::any_of(hand.begin(), hand.end(), [&](Card c) { return g->canTransfer(c); }) &&
            button(transferMode ? "Выберите карту" : "Перевести", W * 0.27f, by, 44 * U))
            transferMode = !transferMode;
        if (hint_ >= 0) {
            for (int i = 0; i < (int)hand.size(); i++)
                if (hand[i] == hint_)
                    DrawRectangleRoundedLinesEx({px[hint_], py[hint_], 20 * U, 29 * U}, 0.15f, 8, U, GOLD_);
        }
        if (hint_ == -2) text(g->def == 0 ? "Совет: берите" : "Совет: пас", W * 0.65f, H * 0.27f, 4.5f * U, GOLD_);
        if (!g->over && me.gems > 0) {
            if (prev && button("Отмена (1 кр.)", W * 0.27f, H * 0.655f, 44 * U)) {
                *g = *prev, prev.reset(), hint_ = -1, wait = 0;
                me.gems--, saveProfile(me, rules);
            } else if (mine && hint_ == -1 && button("Совет (1 кр.)", W * 0.75f, H * 0.655f, 40 * U)) {
                Game probe = *g;
                probe.rules.level = 2;
                probe.bot(0);
                hint_ = -2;
                for (Card c : g->h[0])
                    if (std::find(probe.h[0].begin(), probe.h[0].end(), c) == probe.h[0].end()) hint_ = c;
                me.gems--, saveProfile(me, rules);
            }
        }
        {
            int now = 0;
            for (int i = 0; i < (int)g->table.size(); i++)
                if (g->table[i].d) {
                    now++;
                    if (now > beaten) burst = {(17 + i % 3 * 30) * U, H * 0.35f + (i / 3) * (ch + 8 * U) + ch / 2}, burstT = 0;
                }
            beaten = now;
            burstT += GetFrameTime(), bannerT += GetFrameTime();
            if (burstT < 0.5f)
                for (int i = 0; i < 16; i++) {
                    float a = i * 0.3927f, d = (4 + burstT * (30 + i % 3 * 10)) * U;
                    DrawCircleV({burst.x + std::cos(a) * d, burst.y + std::sin(a) * d}, U * (1 - burstT * 1.8f),
                                Color{255,200,100,255});
                }
            if (bannerT < 0.9f)
                text(banner, W / 2, H * 0.45f, U * std::min(13.0f, 4 + bannerT * 45),
                     Fade(WHITE, std::min(1.0f, (0.9f - bannerT) * 3)));
        }
        myT += GetFrameTime(), botT += GetFrameTime();
        if (!g->over) {
            // нажатие отправляет следующую фразу, бот отвечает через секунду
            if (button("Эмоция", 86 * U, H * 0.27f, 24 * U) && myT > 2) {
                mySay = EMOTES[emote], emote = (emote + 1) % 5, myT = 0;
                botSay = EMOTES[luck() % 5], botT = -1;
            }
            auto bubble = [&](const char* say, float y) {
                panel({18 * U, y - 4 * U, 64 * U, 8 * U}, Fade(BLACK, 0.75f));
                text(say, W / 2, y, 4.2f * U, WHITE);
            };
            if (myT < 2) bubble(mySay, H * 0.71f);
            if (botT > 0 && botT < 2) bubble(botSay, H * 0.19f);
        }
        overTime = g->over ? overTime + GetFrameTime() : 0;
        if (g->over) {
            bool won = g->loser > 0;
            DrawRectangleRec({0, 0, W, H}, {0, 0, 0, 160});
            if (g->loser >= 0) cup(W / 2, H * 0.45f, overTime, won);
            if (won)
                for (int i = 0; i < 80; i++)
                    DrawRectangleRec({std::fmod(i * 37.7f, 100.0f) * U,
                                      std::fmod(overTime * (30 + i % 7 * 8) * U + i * 53 * U, H), 1.5f * U, 2.5f * U},
                                     BACKS[1 + i % 8].a);
            text(g->loser == 0 ? "Вы проиграли" : g->loser < 0 ? "Ничья" : "Вы победили!", W / 2, H * 0.62f, 9 * U, GOLD_);
            if (button("В меню", W / 2, by, 50 * U)) g.reset();
        }
        EndDrawing();
    }
    UnloadFont(font);
    CloseWindow();
}
