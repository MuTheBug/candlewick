// Everything worth telling the user about while they are not looking: trades,
// stops, problems and the daily summary. The Auto Trader posts the same
// messages it sends to Telegram here, whether or not Telegram is set up, and
// the Android app shows them as notifications: from its own engine, or from
// the VPS server while the phone was away (a phone that was offline catches up
// on what it missed, so the last items are also kept in a small file).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cw::feed {

struct Item {
    int64_t seq = 0;   // increasing, never reused (also across restarts when a store is set)
    double time = 0;   // unix seconds
    int kind = 0;      // 0 a trade, 1 a problem or a status change, 2 the daily summary
    std::string text;
    bool loud = false; // it needs the user now: nobody trades, or looks after the positions
};

// Keeps the last items in this file and continues numbering from it.
void setStore(const std::string& path);
void publish(int kind, const std::string& text, bool loud = false);
// Items after `seq` (oldest first, at most `max`).
std::vector<Item> since(int64_t seq, size_t max = 100);
// Like since(), but waits up to `timeoutMs` for something new.
std::vector<Item> waitAfter(int64_t seq, int timeoutMs, size_t max = 100);
int64_t lastSeq();
// Called (on the publishing thread) after each new item.
void setListener(std::function<void()> fn);

}  // namespace cw::feed
