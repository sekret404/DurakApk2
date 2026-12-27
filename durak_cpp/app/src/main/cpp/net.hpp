#pragma once
// Сетевая игра по протоколу server.js. Подключается из main.cpp после функций рисования.
#include <ixwebsocket/IXWebSocket.h>
#include <nlohmann/json.hpp>
#include <psa/crypto.h>
#include <dirent.h>
#include <mutex>
#include <deque>

struct Net {
    using json = nlohmann::json;
    ix::WebSocket ws;
    std::mutex mx;
    std::deque<std::string> inbox;
    std::string name, token, code, info;
    json room;                       // последнее сообщение "room"
    bool started = false, logged = false, transferMode = false, friendsOpen = false;
    std::vector<std::string> friends;
    std::vector<json> gifts;         // забирает main.cpp
    json online = json::array();     // ответ "status"
    std::string add, inviteFrom, inviteCode;
    void saveFriends() {
        std::string s;
        for (auto& f : friends) s += f + "\n";
        s += "\n";
        SaveFileText("friends.txt", &s[0]);
    }
    void askStatus() { send({{"type", "status"}, {"names", friends}}); }
    bool isOnline(const std::string& n) const {
        for (auto& e : online)
            if (e.value("name", "") == n) return e.value("online", false);
        return false;
    }

    static std::string systemCerts() {   // проверяем сервер по сертификатам телефона
        std::string all, dir = "/system/etc/security/cacerts/";
        if (DIR* d = opendir(dir.c_str())) {
            while (dirent* e = readdir(d)) {
                std::ifstream f(dir + e->d_name);
                all.append(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
                all += '\n';
            }
            closedir(d);
        }
        return all;
    }
    void send(const json& j) { ws.send(j.dump()); }
    void hello() { send({{"type", "hello"}, {"name", name}, {"token", token}}); }
    void start() {
        if (started) return;
        started = true;
        psa_crypto_init();
        if (char* t = LoadFileText("net.txt")) {
            char n[32] = "", k[64] = "";
            if (std::sscanf(t, "%31s %63s", n, k) == 2) name = n, token = k;
            UnloadFileText(t);
        }
        if (char* t = LoadFileText("friends.txt")) {
            std::string all = t, one;
            UnloadFileText(t);
            for (char c : all)
                if (c != '\n') one += c;
                else if (!one.empty()) friends.push_back(one), one.clear();
        }
        if (token.size() < 8) {
            std::random_device rd;
            for (int i = 0; i < 32; i++) token += "0123456789abcdef"[rd() % 16];
            name.clear();
        }
        ix::SocketTLSOptions tls;
        tls.caFile = systemCerts();
        ws.setTLSOptions(tls);
        ws.setUrl("wss://durakserver2-0.onrender.com");
        ws.setOnMessageCallback([this](const ix::WebSocketMessagePtr& m) {
            std::lock_guard<std::mutex> l(mx);
            if (m->type == ix::WebSocketMessageType::Message) inbox.push_back(m->str);
            else if (m->type == ix::WebSocketMessageType::Open) inbox.push_back("{\"type\":\"_open\"}");
            else if (m->type == ix::WebSocketMessageType::Close) inbox.push_back("{\"type\":\"_close\"}");
            else if (m->type == ix::WebSocketMessageType::Error)
                inbox.push_back(json{{"type", "error"}, {"text", m->errorInfo.reason}}.dump(-1, ' ', false, json::error_handler_t::replace));
        });
        ws.start();   // переподключается сам
    }
    void poll() {
        std::deque<std::string> q;
        { std::lock_guard<std::mutex> l(mx); q.swap(inbox); }
        for (auto& s : q) try {
            json m = json::parse(s);
            std::string t = m.value("type", "");
            if (t == "_open") { info.clear(); if (name.size() >= 3) hello(); }
            else if (t == "_close") logged = false;
            else if (t == "hello") {
                logged = true, info.clear();
                std::string save = name + " " + token;
                SaveFileText("net.txt", &save[0]);
                if (!friends.empty()) askStatus();
            } else if (t == "room") room = m, info.clear();
            else if (t == "status") online = m["list"];
            else if (t == "invite") inviteFrom = m.value("from", ""), inviteCode = m.value("code", "");
            else if (t == "gift") gifts.push_back(m);
            else if (t == "left") room = json();
            else if (t == "error") info = m.value("text", "ошибка");
        } catch (const std::exception&) { info = "Непонятный ответ сервера"; }
    }
    // экранная клавиатура; возвращает true по кнопке «ОК»
    bool keys(std::string& v, const std::string& abc, size_t max, float y, float H, float U) {
        for (int i = 0; i < (int)abc.size(); i++) {
            Rectangle r{(2 + i % 7 * 13.8f) * U, y + i / 7 * H * 0.065f, 13 * U, H * 0.058f};
            panel(r, {34,34,37,255});
            text(std::string(1, abc[i]), r.x + r.width / 2, r.y + r.height / 2, 5 * U, WHITE);
            if (tapped(r) && v.size() < max) v += abc[i];
        }
        float by = y + ((int)abc.size() + 6) / 7 * H * 0.065f + 6 * U;
        if (button("Стереть", 27 * U, by, 44 * U) && !v.empty()) v.pop_back();
        return button("ОК", 73 * U, by, 44 * U, true);
    }
    // false — выйти в меню
    bool frame(float W, float H, float U) {
        poll();
        if (!info.empty()) text(info.substr(0, 90), W / 2, H * 0.965f, 3 * U, Color{255,120,120,255});
        bool inGame = room.is_object() && room.contains("game") && room["game"].is_object();
        if (button("Назад", 14 * U, H * 0.035f, 24 * U)) {
            if (room.is_object()) send({{"type", "leave"}}), room = json();
            else return false;
            return true;
        }
        if (logged && !inGame && !inviteCode.empty() &&
            button(inviteFrom + " зовёт играть", 66 * U, H * 0.035f, 60 * U, true)) {
            send({{"type", "join"}, {"code", inviteCode}});
            inviteCode.clear(), friendsOpen = false;
        }
        if (logged && !room.is_object() && inviteCode.empty() && button(friendsOpen ? "К комнатам" : "Друзья", 78 * U, H * 0.035f, 36 * U)) {
            friendsOpen = !friendsOpen;
            if (friendsOpen) askStatus();
        }
        if (!logged) {
            text("Придумайте юзернейм", W / 2, H * 0.12f, 6 * U, WHITE);
            text(name.empty() ? "..." : name, W / 2, H * 0.19f, 7 * U, GOLD_);
            text("Первое подключение может занять минуту", W / 2, H * 0.24f, 3.2f * U, GRAY);
            if (keys(name, "abcdefghijklmnopqrstuvwxyz0123456789_", 16, H * 0.28f, H, U) && name.size() >= 3) hello();
        } else if (!room.is_object() && friendsOpen) {
            for (int i = 0; i < (int)friends.size() && i < 6; i++) {
                bool on = isOnline(friends[i]);
                text(friends[i] + (on ? "  в сети" : "  не в сети"), 44 * U, H * (0.11f + 0.05f * i), 4.2f * U, on ? GOLD_ : GRAY);
                if (button("x", 90 * U, H * (0.11f + 0.05f * i), 10 * U)) {
                    friends.erase(friends.begin() + i), saveFriends();
                    break;
                }
            }
            text("Добавить: " + add, W / 2, H * 0.44f, 4.5f * U, WHITE);
            if (keys(add, "abcdefghijklmnopqrstuvwxyz0123456789_", 16, H * 0.47f, H, U) && add.size() >= 3 && friends.size() < 6) {
                friends.push_back(add), add.clear();
                saveFriends(), askStatus();
            }
        } else if (!room.is_object()) {
            text(name, W / 2, H * 0.11f, 6 * U, GOLD_);
            if (button("Создать подкидного", W / 2, H * 0.20f, 80 * U, true)) send({{"type", "create"}, {"trans", false}});
            if (button("Создать переводного", W / 2, H * 0.27f, 80 * U, true)) send({{"type", "create"}, {"trans", true}});
            text("Код комнаты: " + code, W / 2, H * 0.37f, 5.5f * U, WHITE);
            if (keys(code, "1234567890", 4, H * 0.42f, H, U) && code.size() == 4) send({{"type", "join"}, {"code", code}});
        } else if (!inGame) {
            text("Комната " + room.value("code", ""), W / 2, H * 0.15f, 9 * U, GOLD_);
            int i = 0;
            for (auto& p : room["players"]) text(p.get<std::string>(), W / 2, H * (0.27f + 0.06f * i++), 5 * U, WHITE);
            int shown = 0;
            for (auto& f : friends)
                if (shown < 3 && button("Позвать " + f, W / 2, H * (0.55f + 0.06f * shown++), 70 * U))
                    send({{"type", "invite"}, {"to", f}});
            if (room.value("host", "") == name) {
                if (button("Начать", W / 2, H * 0.75f, 70 * U, true)) send({{"type", "start"}});
            } else text("Ждём, пока хозяин начнёт", W / 2, H * 0.75f, 4 * U, GRAY);
        } else game(W, H, U);
        return true;
    }
    void game(float W, float H, float U) {
        const json& G = room["game"];
        int you = G["you"], def = G["def"], att = G["att"], trc = G["trc"];
        bool take = G["take"], over = G["over"], mine = false;
        for (int p : G["can"]) mine |= p == you;
        trumpSuit = trc / 13;
        for (int p = 0, k = 0; p < (int)room["players"].size(); p++) {
            if (p == you) continue;
            text(room["players"][p].get<std::string>() + ": " + std::to_string(G["counts"][p].get<int>()) +
                 (p == def ? "  отбивается" : p == att ? "  ходит" : ""),
                 W / 2, H * (0.085f + 0.028f * k++), 3.8f * U, p == def ? GOLD_ : WHITE);
        }
        suit(trumpSuit, 8 * U, H * 0.27f, 8 * U, trumpSuit % 2 ? RED : WHITE);
        text("В колоде: " + std::to_string(G["deck"].get<int>()), 30 * U, H * 0.27f, 4.5f * U, WHITE);
        std::vector<int> open, hand = G["hand"].get<std::vector<int>>();
        int i = 0;
        for (auto& p : G["table"]) {
            float x = (8 + i % 3 * 30) * U, y = H * (0.31f + 0.15f * (i / 3));
            cardFace(p["a"].get<int>(), {x, y, 18 * U, 26 * U});
            if (p.contains("d")) cardFace(p["d"].get<int>(), {x + 6 * U, y + 6 * U, 18 * U, 26 * U});
            else open.push_back(p["a"].get<int>());
            i++;
        }
        int rows = ((int)hand.size() + 5) / 6;
        float rowH = std::min(23 * U, H * 0.22f / std::max(rows, 1));
        for (int k = 0; k < (int)hand.size(); k++) {
            int c = hand[k];
            Rectangle r{(2 + k % 6 * 16.2f) * U, H * 0.955f - 22 * U - (rows - 1 - k / 6) * rowH, 15 * U, 22 * U};
            cardFace(c, r, !mine);
        }
        for (int k = (int)hand.size() - 1; k >= 0 && mine && !over; k--) {
            Rectangle r{(2 + k % 6 * 16.2f) * U, H * 0.955f - 22 * U - (rows - 1 - k / 6) * rowH, 15 * U, 22 * U};
            if (!tapped(r)) continue;
            int c = hand[k];
            json msg{{"type", "play"}, {"card", c}};
            if (you == def && !open.empty()) {
                if (transferMode) msg["to"] = "tr";
                else for (int a : open)
                    if ((c / 13 == a / 13 && c % 13 > a % 13) || (c / 13 == trumpSuit && a / 13 != trumpSuit)) { msg["to"] = a; break; }
            }
            send(msg), transferMode = false;
            break;
        }
        float by = H * 0.66f;
        if (mine && !over && !G["table"].empty() && button(you == def ? "Беру" : take ? "Пас" : "Бито", 73 * U, by, 44 * U, true))
            send({{"type", "pass"}});
        if (mine && !over && you == def && room.value("trans", false) && !open.empty() &&
            button(transferMode ? "Выберите карту" : "Перевести", 27 * U, by, 44 * U))
            transferMode = !transferMode;
        if (over) {
            int loser = G["loser"];
            text(loser == you ? "Вы проиграли" : loser < 0 ? "Ничья" : "Вы победили!", W / 2, H * 0.60f, 8 * U, GOLD_);
            if (room.value("host", "") == name && button("Ещё раз", W / 2, H * 0.67f, 50 * U, true)) send({{"type", "start"}});
        }
    }
};
