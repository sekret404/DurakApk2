#include "engine.hpp"
#include "raylib.h"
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
static const Color GOLD_ = {255,180,84,255}, IVORY = {255,248,236,255}, FELT = {23,86,76,255};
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
static bool button(const std::string& s, float x, float y, float w) {
    Rectangle r{x - w / 2, y - 5 * U, w, 10 * U};
    DrawRectangleRounded(r, 0.4f, 8, GOLD_);
    text(s, x, y, 4.5f * U, BLACK);
    return IsMouseButtonPressed(0) && CheckCollisionPointRec(GetMousePosition(), r);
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
static void cardFace(Card c, Rectangle r, bool dim = false) {
    static const char* ranks[] = {"2","3","4","5","6","7","8","9","10","В","Д","К","Т"};
    Color ink = suitOf(c) % 2 ? Color{200,30,60,255} : Color{25,25,30,255};
    DrawRectangleRounded(r, 0.15f, 8, dim ? Color{190,185,175,255} : IVORY);
    DrawRectangleRoundedLines(r, 0.15f, 8, GRAY);
    if (face == 1) {   // «Классика»: значки в углах
        suit(suitOf(c), r.x + r.width * 0.28f, r.y + r.height * 0.36f, r.height * 0.15f, ink);
        suit(suitOf(c), r.x + r.width * 0.75f, r.y + r.height * 0.15f, r.height * 0.13f, ink);
        text(ranks[rankOf(c)], r.x + r.width * 0.72f, r.y + r.height * 0.85f, r.height * 0.18f, ink);
    }
    text(ranks[rankOf(c)], r.x + r.width * 0.28f, r.y + r.height * 0.17f, r.height * 0.24f, ink);
    suit(suitOf(c), r.x + r.width / 2, r.y + r.height * 0.62f, r.height * 0.42f, ink);
}

struct Back { const char* name; int price; Color base, line; };
static const Back BACKS[] = {{"Классика", 0, {120,30,50,255}, {255,180,84,255}},
    {"Океан", 30, {20,60,110,255}, {99,230,190,255}}, {"Огонь", 80, {150,45,10,255}, {255,210,60,255}},
    {"Ночь", 150, {20,18,40,255}, {192,132,252,255}}};
static void cardBack(int k, Rectangle r) {
    DrawRectangleRounded(r, 0.15f, 8, BACKS[k].base);
    Rectangle in{r.x + r.width * 0.12f, r.y + r.height * 0.09f, r.width * 0.76f, r.height * 0.82f};
    DrawRectangleRoundedLinesEx(in, 0.15f, 8, r.width * 0.05f, BACKS[k].line);
    suit(3, r.x + r.width / 2, r.y + r.height / 2, r.width * 0.55f, BACKS[k].line);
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
    loadProfile(me, rules);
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
        if (back < 0 || back > 3) back = 0;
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
        std::sscanf(t, "%d %d", &theme, &face);
        theme = theme >= 0 && theme < 3 ? theme : 0, face = face == 1;
        UnloadFileText(t);
    }
    bool shop = false, awards = false;
    // 0 — без ставки; остальные значения из оригинала
    const long long BETS[] = {0, 100, 250, 500, 1000, 2500, 5000, 10000, 25000, 50000,
                              100000, 250000, 500000, 1000000, 2500000, 5000000, 10000000};
    int betId = 0;
    long long stake = 0;           // ставка текущей партии
    std::unique_ptr<Game> prev;   // партия до вашего последнего хода
    int hint = -1;                // -1 нет, -2 «взять/пас», иначе карта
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
        ClearBackground(felts[theme]);
        if (!g && shop) {
            text("МАГАЗИН", W / 2, H * 0.10f, 10 * U, GOLD_);
            text("Монеты " + std::to_string(me.coins) + "   Кристаллы " + std::to_string(me.gems),
                 W / 2, H * 0.17f, 4.5f * U, IVORY);
            for (int i = 0; i < (int)CHESTS.size(); i++) {
                const Chest& c = CHESTS[i];
                if (!button(std::string(c.name) + " — " + std::to_string(c.price) + " крист.",
                            W / 2, H * (0.26f + i * 0.08f), 80 * U)) continue;
                prizeTime = 0;
                if (me.gems < c.price) { prize = "Не хватает кристаллов"; continue; }
                std::vector<int> w;
                for (auto& d : c.drops) w.push_back(d.weight);
                const Drop& d = c.drops[std::discrete_distribution<int>(w.begin(), w.end())(luck)];
                me.gems -= c.price, ex.chests++, saveExtra(ex);
                if (d.type == 'm') me.coins += d.amount; else me.gems += d.amount;
                prize = "+" + std::to_string(d.amount) + (d.type == 'm' ? " монет" : " кристаллов");
                saveProfile(me, rules);
            }
            if (button("5000 монет = 1 кристалл", W / 2, H * 0.68f, 80 * U) && me.coins >= 5000)
                me.coins -= 5000, me.gems++, saveProfile(me, rules);
            int nb = (back + 1) % 4;
            if (button(std::string("Рубашка: ") + BACKS[back].name +
                       (owned & (1 << nb) || !BACKS[nb].price ? "  ›" : "  › " + std::to_string(BACKS[nb].price) + " кр."),
                       W / 2, H * 0.215f, 80 * U)) {
                if (!(owned & (1 << nb)) && me.gems >= BACKS[nb].price)
                    me.gems -= BACKS[nb].price, owned |= 1 << nb, saveProfile(me, rules);
                back = owned & (1 << nb) ? nb : 0;
                char b[32];
                std::snprintf(b, sizeof b, "%d %d", back, owned);
                SaveFileText("skins.txt", b);
            }
            cardBack(back, {2 * U, H * 0.73f, 12 * U, 17 * U});
            prizeTime += GetFrameTime();
            text(prize, W / 2, H * 0.77f, U * std::min(7.0f, 2 + prizeTime * 14), GOLD_);
            if (button("Назад", W / 2, H * 0.88f, 50 * U)) shop = false, prize.clear();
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
            text("ДУРАК", W / 2, H * 0.14f, 14 * U, GOLD_);
            avatar(frame, 13 * U, H * 0.08f);
            text(FRAMES[frame], 13 * U, H * 0.08f + 15 * U, 3.5f * U, IVORY);
            if (IsMouseButtonPressed(0) && CheckCollisionPointRec(GetMousePosition(), {3 * U, H * 0.08f - 10 * U, 20 * U, 20 * U})) {
                frame = (frame + 1) % 6;
                char b[8];
                std::snprintf(b, sizeof b, "%d", frame);
                SaveFileText("frame.txt", b);
            }
            text("Уровень " + std::to_string(me.xp / 100 + 1) + "  (" + std::to_string(me.xp % 100) + "/100)",
                 W / 2, H * 0.22f, 5 * U, IVORY);
            text("Победы " + std::to_string(me.wins) + "   Поражения " + std::to_string(me.losses) +
                 "   Ничьи " + std::to_string(me.draws), W / 2, H * 0.26f, 4 * U, IVORY);
            if (button("Магазин", W / 2, H * 0.82f, 70 * U)) shop = true;
            if (button("Достижения", W * 0.27f, H * 0.90f, 44 * U)) awards = true, page = 0;
            if (button("Задания", W * 0.75f, H * 0.90f, 40 * U)) tasks = true;
            if (button("Колода: " + std::to_string(rules.deck), W / 2, H * 0.34f, 70 * U))
                rules.deck = rules.deck == 24 ? 36 : rules.deck == 36 ? 52 : 24;
            int maxP = rules.deck == 24 ? 4 : 6;
            rules.players = std::min(rules.players, maxP);
            if (button("Игроков: " + std::to_string(rules.players), W / 2, H * 0.42f, 70 * U))
                rules.players = rules.players >= maxP ? 2 : rules.players + 1;
            if (button(rules.transfer ? "Переводной" : "Подкидной", W / 2, H * 0.50f, 70 * U))
                rules.transfer = !rules.transfer;
            const char* lv[] = {"лёгкий", "обычный", "сложный"};
            if (button(std::string("Бот: ") + lv[rules.level], W / 2, H * 0.58f, 70 * U))
                rules.level = (rules.level + 1) % 3;
            if (BETS[betId] > me.coins) betId = 0;
            if (button(betId ? "Ставка: " + std::to_string(BETS[betId]) : std::string("Без ставки"),
                       W / 2, H * 0.297f, 70 * U)) {
                betId = (betId + 1) % (int)(sizeof BETS / sizeof BETS[0]);
                if (BETS[betId] > me.coins) betId = 0;
            }
            const char* themes[] = {"изумруд", "сапфир", "рубин"};
            bool st = false;
            if (button(std::string("Стол: ") + themes[theme], W * 0.27f, H * 0.66f, 44 * U))
                theme = (theme + 1) % 3, st = true;
            if (button(face ? "Классика" : "Минимал", W * 0.75f, H * 0.66f, 40 * U))
                face = !face, st = true;
            if (st) {
                char buf[16];
                std::snprintf(buf, sizeof buf, "%d %d", theme, face);
                SaveFileText("style.txt", buf);
            }
            if (button("Играть", W / 2, H * 0.72f, 70 * U))
                stake = BETS[betId], me.coins -= stake, saveProfile(me, rules), counted = false,
                g = std::make_unique<Game>(rules, (unsigned)time(nullptr)), wait = 0, std::fill(live, live + 52, false), prev.reset(), hint = -1;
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
            if (a.empty()) { if (wait > 1.2f) g->endRound(), wait = 0; }
            else if (botId >= 0 && wait > (mine ? 3.0f : 0.9f)) g->bot(botId), wait = 0, hint = -1;
        }
        for (int p = 1; p < (int)g->h.size(); p++)
            text("Бот " + std::to_string(p) + ": " + std::to_string(g->h[p].size()) +
                 (p == g->def ? " (отбивается)" : ""), W / 2, H * 0.05f + p * 5 * U, 4 * U, IVORY);
        suit(g->trump, W * 0.16f, H * 0.30f, 7 * U, g->trump % 2 ? RED : BLACK);
        text("Козырь   В колоде: " + std::to_string(g->d.size()),
             W / 2, H * 0.30f, 4.5f * U, GOLD_);
        for (int p = 1; p < (int)g->h.size(); p++)
            for (int i = 0; i < std::min((int)g->h[p].size(), 6); i++)
                cardBack(back, {2 * U + i * 2.5f * U, H * 0.05f + p * 5 * U - 2.2f * U, 3 * U, 4.4f * U});
        if (!g->d.empty()) cardBack(back, {86 * U, H * 0.07f, 10 * U, 14 * U});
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
        int rows = ((int)hand.size() + 5) / 6;
        for (int i = 0; i < (int)hand.size(); i++) {
            Rectangle r{2 * U + (i % 6) * 16.2f * U,
                        H - 4 * U - (rows - i / 6) * std::min(ch, H * 0.2f / std::max(rows, 1)), 15 * U, 22 * U};
            // раздача: карты летят из колоды слева
            fly(hand[i], r, 86 * U, H * 0.07f, !mine);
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
            for (int i = (int)hand.size() - 1; i >= 0; i--) {
                Rectangle r{2 * U + (i % 6) * 16.2f * U,
                            H - 4 * U - (rows - i / 6) * std::min(ch, H * 0.2f / std::max(rows, 1)), 15 * U, 22 * U};
                if (CheckCollisionPointRec(GetMousePosition(), r)) {
                    Game before = *g;
                    if (g->play(0, hand[i], transferMode))
                        wait = 0, transferMode = false, hint = -1, prev = std::make_unique<Game>(before);
                    break;
                }
            }
        float by = H * 0.70f;
        if (mine && !g->table.empty() && button(g->def == 0 ? "Беру" : g->take ? "Пас" : "Бито", W * 0.75f, by, 40 * U))
        {
            Game before = *g;
            if (g->pass(0)) wait = 0, hint = -1, prev = std::make_unique<Game>(before);
        }
        if (mine && g->def == 0 && std::any_of(hand.begin(), hand.end(), [&](Card c) { return g->canTransfer(c); }) &&
            button(transferMode ? "Выберите карту" : "Перевести", W * 0.27f, by, 44 * U))
            transferMode = !transferMode;
        if (hint >= 0) {
            for (int i = 0; i < (int)hand.size(); i++)
                if (hand[i] == hint)
                    DrawRectangleRoundedLinesEx({px[hint], py[hint], 15 * U, 22 * U}, 0.15f, 8, U, GOLD_);
        }
        if (hint == -2) text(g->def == 0 ? "Совет: берите" : "Совет: пас", W / 2, H * 0.65f, 5 * U, GOLD_);
        if (!g->over && me.gems > 0) {
            if (prev && button("Отмена (1 кр.)", W * 0.27f, H * 0.245f, 44 * U)) {
                *g = *prev, prev.reset(), hint = -1, wait = 0;
                me.gems--, saveProfile(me, rules);
            } else if (mine && hint == -1 && button("Совет (1 кр.)", W * 0.75f, H * 0.245f, 40 * U)) {
                Game probe = *g;
                probe.rules.level = 2;
                probe.bot(0);
                hint = -2;
                for (Card c : g->h[0])
                    if (std::find(probe.h[0].begin(), probe.h[0].end(), c) == probe.h[0].end()) hint = c;
                me.gems--, saveProfile(me, rules);
            }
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
                                     BACKS[i % 4].line);
            text(g->loser == 0 ? "Вы проиграли" : g->loser < 0 ? "Ничья" : "Вы победили!", W / 2, H * 0.62f, 9 * U, GOLD_);
            if (button("В меню", W / 2, by, 50 * U)) g.reset();
        }
        EndDrawing();
    }
    UnloadFont(font);
    CloseWindow();
}
