// OpenAI-compatible chat completions client, used for "your own AI"
// providers such as Qwen on Alibaba Cloud Model Studio, DeepSeek,
// OpenRouter or a local Ollama / LM Studio server.
#include "ai/claude_cli.hpp"
#include "core/util.hpp"
#include "net/http.hpp"

namespace cw {

using json = nlohmann::json;

json extractJsonObject(const std::string& text, std::string* err) {
    std::string t = text;
    // Strip a ```json ... ``` fence if the model added one.
    if (size_t f = t.find("```"); f != std::string::npos) {
        size_t start = t.find('\n', f);
        size_t end = t.find("```", start == std::string::npos ? f + 3 : start);
        if (start != std::string::npos && end != std::string::npos) t = t.substr(start + 1, end - start - 1);
    }
    size_t a = t.find('{');
    if (a == std::string::npos) {
        if (err) *err = "no JSON object in the reply";
        return json();
    }
    // Find the matching closing brace, respecting strings.
    int depth = 0;
    bool inStr = false, esc = false;
    for (size_t i = a; i < t.size(); ++i) {
        char ch = t[i];
        if (inStr) {
            if (esc) esc = false;
            else if (ch == '\\') esc = true;
            else if (ch == '"') inStr = false;
            continue;
        }
        if (ch == '"') inStr = true;
        else if (ch == '{') ++depth;
        else if (ch == '}' && --depth == 0) {
            try {
                return json::parse(t.substr(a, i - a + 1));
            } catch (const std::exception& e) {
                if (err) *err = std::string("invalid JSON: ") + e.what();
                return json();
            }
        }
    }
    if (err) *err = "the JSON object in the reply is cut off";
    return json();
}

static std::string chatUrl(std::string base) {
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (base.size() >= 17 && base.substr(base.size() - 17) == "/chat/completions") return base;
    return base + "/chat/completions";
}

// Message content may be a string or a list of {type, text} parts.
static std::string contentText(const json& msg) {
    if (!msg.contains("content")) return {};
    const json& c = msg["content"];
    if (c.is_string()) return c.get<std::string>();
    std::string out;
    if (c.is_array())
        for (const auto& part : c)
            if (part.is_object() && part.value("type", "") == "text") out += part.value("text", "");
    return out;
}

ClaudeResult runOpenAICompatible(const ClaudeRequest& req, const std::atomic<bool>* cancel) {
    ClaudeResult res;
    double started = monoSeconds();
    if (req.apiBaseUrl.empty()) {
        res.error = "no API base URL set (Settings > AI)";
        return res;
    }
    if (req.apiKey.empty()) {
        res.error = "no API key set for " + req.apiName + " (Settings > AI)";
        return res;
    }
    if (req.model.empty()) {
        res.error = "no model name set for " + req.apiName + " (Settings > AI)";
        return res;
    }
    const bool wantJson = !req.jsonSchema.empty();
    std::string user = req.prompt;
    if (wantJson) {
        user += "\n\nReply with ONLY one JSON object, no markdown and no text around it, matching this JSON "
                "Schema:\n" +
                req.jsonSchema;
    }
    json messages = json::array({{{"role", "system"}, {"content", req.systemPrompt}}, {{"role", "user"}, {"content", user}}});

    json extra = json::object();
    if (!trim(req.extraBody).empty()) {
        try {
            extra = json::parse(req.extraBody);
        } catch (const std::exception& e) {
            res.error = std::string("extra request JSON is invalid: ") + e.what();
            return res;
        }
        if (!extra.is_object()) {
            res.error = "extra request JSON must be an object like {\"temperature\": 0.3}";
            return res;
        }
    }

    std::vector<std::string> headers = {"Authorization: Bearer " + req.apiKey, "Content-Type: application/json"};
    for (int attempt = 0; attempt < 2; ++attempt) {
        json body = {{"model", req.model}, {"messages", messages}};
        if (wantJson && req.jsonMode == 1) body["response_format"] = {{"type", "json_object"}};
        if (wantJson && req.jsonMode == 2) {
            json schema = json::parse(req.jsonSchema);
            body["response_format"] = {{"type", "json_schema"},
                                       {"json_schema", {{"name", "response"}, {"strict", true}, {"schema", schema}}}};
        }
        for (auto& [k, v] : extra.items()) body[k] = v;

        double left = req.timeoutSec - (monoSeconds() - started);
        if (left < 5) {
            res.error = req.apiName + " timed out";
            return res;
        }
        HttpResponse r = httpRequest("POST", chatUrl(req.apiBaseUrl), headers, body.dump(), static_cast<long>(left), cancel);
        res.durationSec = monoSeconds() - started;
        if (cancel && cancel->load()) {
            res.error = req.apiName + " request cancelled";
            return res;
        }
        if (!r.error.empty()) {
            res.error = req.apiName + ": " + r.error;
            return res;
        }
        json j;
        try {
            j = json::parse(r.body);
        } catch (...) {
            res.error = req.apiName + ": HTTP " + std::to_string(r.status) + ", unexpected reply: " + r.body.substr(0, 300);
            return res;
        }
        if (r.status != 200 || j.contains("error")) {
            std::string msg;
            if (j.contains("error")) {
                const json& e = j["error"];
                msg = e.is_object() ? e.value("message", e.dump()) : e.dump();
            } else {
                msg = r.body.substr(0, 300);
            }
            res.error = req.apiName + " error (HTTP " + std::to_string(r.status) + "): " + msg;
            if (r.status == 401) res.error += ". Check the API key and that it matches this base URL.";
            return res;
        }
        if (j.contains("usage") && j["usage"].is_object()) {
            res.inputTokens += j["usage"].value("prompt_tokens", 0L);
            res.outputTokens += j["usage"].value("completion_tokens", 0L);
        }
        if (!j.contains("choices") || !j["choices"].is_array() || j["choices"].empty()) {
            res.error = req.apiName + ": the reply has no choices";
            return res;
        }
        const json& msg = j["choices"][0].value("message", json::object());
        std::string text = contentText(msg);
        res.text = text;
        if (!wantJson) {
            res.ok = true;
            return res;
        }
        std::string perr;
        json obj = extractJsonObject(text, &perr);
        if (obj.is_object()) {
            res.structured = obj;
            res.ok = true;
            res.error.clear();
            return res;
        }
        // One corrective retry.
        messages.push_back({{"role", "assistant"}, {"content", text}});
        messages.push_back({{"role", "user"},
                            {"content", "That reply could not be used (" + perr +
                                            "). Send the answer again as ONLY the JSON object."}});
        res.error = req.apiName + " did not return valid JSON (" + perr + ")";
    }
    return res;
}

ClaudeResult runAi(const ClaudeRequest& req, const std::atomic<bool>* cancel) {
    return req.useApi ? runOpenAICompatible(req, cancel) : runClaude(req, cancel);
}

}  // namespace cw
