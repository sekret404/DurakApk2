#include "app/src/main/cpp/engine.hpp"
#include <cstdio>
int main() {
    int games = 0, fail = 0;
    for (int deck : {24, 36, 52})
    for (int n = 2; n <= (deck == 24 ? 4 : 6); n++)
    for (int tr = 0; tr < 2; tr++)
    for (int lv = 0; lv < 3; lv++)
    for (unsigned seed = 0; seed < 100; seed++) {
        durak::Game g({deck, n, lv, tr == 1}, seed);
        int steps = 0;
        while (!g.over && steps++ < 5000) {
            auto a = g.actors();
            if (a.empty()) g.endRound(); else g.bot(a[0]);
        }
        games++;
        if (!g.over) fail++;
    }
    std::printf("games=%d unfinished=%d\n", games, fail);
    return fail != 0;
}
