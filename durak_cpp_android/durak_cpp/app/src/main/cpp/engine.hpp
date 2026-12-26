#pragma once
// Ядро «Дурака», перенесённое из index.html. Карта: 0..51 (масть*13 + достоинство).
#include <algorithm>
#include <optional>
#include <random>
#include <vector>

namespace durak {
using Card = int;
inline int rankOf(Card c) { return c % 13; }
inline int suitOf(Card c) { return c / 13; }

struct Pair { Card a; std::optional<Card> d; };
struct Rules { int deck = 36, players = 2, level = 1; bool transfer = false, all = true, draw = true; };

class Game {
public:
    Rules rules;
    std::vector<std::vector<Card>> h;   // руки; 0 — человек
    std::vector<Card> d;                // колода, d[0] — козырная карта
    std::vector<Pair> table;
    std::vector<int> passed;
    int trump = 0, att = 0, def = 1, limit = 6;
    bool take = false, opened = false, bito = false, over = false;
    int loser = -1;                     // -1 при over — ничья

    Game(Rules r, unsigned seed) : rules(r), rng(seed) {
        int n = r.deck == 24 ? std::min(r.players, 4) : r.players;
        int low = r.deck == 24 ? 7 : r.deck == 36 ? 4 : 0;
        for (int s = 0; s < 4; s++)
            for (int k = low; k < 13; k++) d.push_back(13 * s + k);
        std::shuffle(d.begin(), d.end(), rng);
        for (int i = 0; i < n; i++) {
            h.emplace_back(d.end() - 6, d.end());
            d.resize(d.size() - 6);
        }
        trump = suitOf(d.empty() ? h.back()[0] : d[0]);
        int best = 99;
        for (int p = 0; p < n; p++)
            for (Card c : h[p])
                if (suitOf(c) == trump && rankOf(c) < best) best = rankOf(c), att = p;
        def = next(att);
    }

    bool alive(int p) const { return !h[p].empty() || !d.empty(); }
    int next(int p) const {
        int n = (int)h.size();
        for (int i = 1; i <= n; i++)
            if (alive((p + i) % n)) return (p + i) % n;
        return p;
    }
    bool beats(Card x, Card y) const {
        return suitOf(x) == suitOf(y) ? rankOf(x) > rankOf(y) : suitOf(x) == trump;
    }
    bool hasOpen() const {
        for (auto& p : table) if (!p.d) return true;
        return false;
    }
    bool rankOnTable(Card c) const {
        for (auto& p : table)
            if (rankOf(p.a) == rankOf(c) || (p.d && rankOf(*p.d) == rankOf(c))) return true;
        return false;
    }
    bool room() const { return (int)table.size() < std::min(bito ? 6 : 5, limit); }
    bool canTransfer(Card c) const {
        int to = next(def);
        if (!rules.transfer || take || to == def || table.empty()) return false;
        for (auto& p : table)
            if (p.d || rankOf(p.a) != rankOf(c)) return false;
        return h[to].size() > table.size();
    }

    // Кто сейчас может сделать ход или сказать «пас»
    std::vector<int> actors() const {
        if (over) return {};
        if (table.empty()) return {att};
        std::vector<int> out;
        bool open = !take && hasOpen();
        if (open) out.push_back(def);
        if (!room()) return out;
        for (int p = 0; p < (int)h.size(); p++) {
            if (p == def || h[p].empty() || has(passed, p)) continue;
            if (p != att && (!opened || (!rules.all && p != next(def)))) continue;
            bool any = std::any_of(h[p].begin(), h[p].end(), [&](Card c) { return rankOnTable(c); });
            if (any || p == att) out.push_back(p);
        }
        return out;
    }

    // Отбой (или перевод, если transferIt). false — ход запрещён.
    bool play(int p, Card c, bool transferIt = false) {
        if (over || !has(actors(), p) || !has(h[p], c)) return false;
        if (p == def && !table.empty()) {
            if (transferIt) {
                if (!canTransfer(c)) return false;
                int to = next(def);
                remove(p, c);
                table.push_back({c, {}});
                att = p, def = to, opened = false, limit = (int)h[to].size();
            } else {
                auto it = std::find_if(table.begin(), table.end(),
                    [&](const Pair& x) { return !x.d && beats(c, x.a); });
                if (it == table.end()) return false;
                remove(p, c);
                it->d = c;
            }
        } else {
            if (!table.empty() && (!room() || !rankOnTable(c))) return false;
            if (table.empty()) limit = (int)h[def].size();
            remove(p, c);
            table.push_back({c, {}});
        }
        passed.clear();
        return true;
    }

    // «Беру» для защитника, «Пас / Бито» для остальных
    bool pass(int p) {
        if (over || table.empty() || !has(actors(), p)) return false;
        if (p == def) {
            if (take || !hasOpen()) return false;
            take = true, passed.clear();
        } else {
            passed.push_back(p);
            if (p == att) opened = true;
        }
        return true;
    }

    // Вызывать, когда actors() пуст
    void endRound() {
        if (over || table.empty()) return;
        if (take)
            for (auto& x : table) {
                h[def].push_back(x.a);
                if (x.d) h[def].push_back(*x.d);
            }
        else bito = true;
        table.clear(), passed.clear(), opened = false;
        int n = (int)h.size();
        auto draw = [&](int p) {
            while (h[p].size() < 6 && !d.empty()) h[p].push_back(d.back()), d.pop_back();
        };
        for (int i = 0; i < n; i++)
            if ((att + i) % n != def) draw((att + i) % n);
        draw(def);
        std::vector<int> left;
        for (int p = 0; p < n; p++) if (alive(p)) left.push_back(p);
        if (left.size() < 2) {
            over = true;
            loser = !left.empty() ? left[0] : rules.draw ? -1 : def;
            return;
        }
        att = take ? next(def) : alive(def) ? def : next(def);
        def = next(att);
        take = false;
    }

    // Один ход бота (уровни 0 — лёгкий, 1 — обычный, 2 — сложный)
    void bot(int p) {
        bool defending = p == def && !take && !table.empty();
        std::vector<Card> t = h[p];
        std::sort(t.begin(), t.end(), [&](Card x, Card y) {
            bool a = suitOf(x) == trump, b = suitOf(y) == trump;
            return a != b ? b : rankOf(x) < rankOf(y);
        });
        auto pairs = [&](Card c) {
            return std::count_if(t.begin(), t.end(), [&](Card x) { return rankOf(x) == rankOf(c); });
        };
        if (defending) {
            for (Card c : t)
                if (canTransfer(c) && (suitOf(c) != trump || d.empty() || rankOf(c) < rankOf(t[0]) + 4)) {
                    play(p, c, true);
                    return;
                }
            auto plan = defencePlan(p, t);
            bool lazy = rules.level == 0 && rng() % 5 == 0;
            if (plan && !lazy) { play(p, *plan); return; }
            for (Card c : t) if (canTransfer(c)) { play(p, c, true); return; }
            pass(p);
            return;
        }
        std::vector<Card> ok;
        for (Card c : t) if (table.empty() || rankOnTable(c)) ok.push_back(c);
        std::optional<Card> pick;
        if (table.empty()) {
            pick = t[0];
            for (Card c : t)
                if (suitOf(c) != trump && rankOf(c) <= rankOf(t[0]) + 2 && pairs(c) > 1) { pick = c; break; }
        } else {
            for (Card c : ok) if (suitOf(c) != trump || d.empty()) { pick = c; break; }
        }
        if (pick && rules.level == 0 && !ok.empty()) pick = ok[rng() % ok.size()];
        if (pick && rules.level == 2 && d.empty() &&
            std::count_if(h.begin(), h.end(), [](auto& v) { return !v.empty(); }) == 2)
            for (Card c : ok)
                if (std::none_of(h[def].begin(), h[def].end(), [&](Card y) { return beats(y, c); })) { pick = c; break; }
        if (!pick || !play(p, *pick)) pass(p);
    }

private:
    std::mt19937 rng;
    static bool has(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }
    void remove(int p, Card c) { h[p].erase(std::find(h[p].begin(), h[p].end(), c)); }

    // Карта для первой атаки из плана отбоя; пусто — выгоднее взять
    std::optional<Card> defencePlan(int p, std::vector<Card> t) const {
        std::vector<Card> open;
        for (auto& x : table) if (!x.d) open.push_back(x.a);
        // тот же порядок, что в play(): бьём по очереди выкладки
        std::optional<Card> first;
        for (Card a : open) {
            auto it = std::find_if(t.begin(), t.end(), [&](Card c) { return beats(c, a); });
            if (it == t.end()) return {};
            Card use = *it;
            for (Card c : t)
                if (beats(c, a) && rankOnTable(c) && (suitOf(c) == trump) == (suitOf(use) == trump) &&
                    rankOf(c) <= rankOf(use) + 2) { use = c; break; }
            if (p && d.size() > 6 && suitOf(use) == trump && rankOf(use) >= 11 && rankOf(a) < 7 && table.size() < 3)
                return {};
            if (!first) first = use;
            t.erase(std::find(t.begin(), t.end(), use));
        }
        return first;
    }
};
}
