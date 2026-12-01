#include "notify/notifier.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <thread>

#include "core/log.hpp"
#include "core/util.hpp"
#include "net/http.hpp"

namespace cw {

Notifier::Notifier(std::string botToken, std::string chatId) : token_(std::move(botToken)), chat_(std::move(chatId)) {
    if (enabled()) worker_ = std::make_unique<Worker>("notify");
}

Notifier::~Notifier() {
    if (!worker_) return;
    double until = monoSeconds() + 5;
    while (worker_->pending() > 0 && monoSeconds() < until) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

std::string Notifier::sendNow(const std::string& text) {
    if (!enabled()) return "Telegram is not set up (bot token and chat id)";
    nlohmann::json body = {{"chat_id", chat_}, {"text", "Candlewick: " + text}, {"disable_web_page_preview", true}};
    HttpResponse r = httpRequest("POST", "https://api.telegram.org/bot" + token_ + "/sendMessage",
                                 {"Content-Type: application/json"}, body.dump(), 20);
    if (r.ok()) return "";
    std::string why = r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error;
    try {
        auto j = nlohmann::json::parse(r.body);
        if (j.contains("description")) why += ": " + j["description"].get<std::string>();
    } catch (...) {
    }
    return why;
}

void Notifier::send(const std::string& text) {
    if (!enabled() || !worker_) return;
    worker_->post([this, text] {
        std::string err = sendNow(text);
        if (!err.empty()) logWarn("Telegram alert failed: " + err);
    });
}

}  // namespace cw
