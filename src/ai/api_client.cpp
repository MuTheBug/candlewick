// HTTP AI providers: Claude through the Anthropic Messages API, and any
// OpenAI-compatible chat completions API ("your own AI": Qwen on Alibaba
// Cloud Model Studio, DeepSeek, OpenRouter, a local Ollama / LM Studio...).
#include <chrono>
#include <thread>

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

bool isAnthropicApi(const std::string& baseUrl) { return baseUrl.find("api.anthropic.com") != std::string::npos; }

// ---- Claude through the Anthropic Messages API -------------------------------------

static std::string messagesUrl(std::string base) {
    while (!base.empty() && base.back() == '/') base.pop_back();
    auto endsWith = [&](const std::string& t) { return base.size() >= t.size() && base.compare(base.size() - t.size(), t.size(), t) == 0; };
    if (endsWith("/v1/messages")) return base;
    if (endsWith("/v1")) return base + "/messages";
    return base + "/v1/messages";
}

// Structured outputs accept a subset of JSON Schema: no numeric or string
// limits, and every object must say additionalProperties: false. The app's
// parsers check the limits on the reply anyway, so they are dropped here.
static void sanitizeSchema(json& s) {
    if (s.is_array()) {
        for (auto& v : s) sanitizeSchema(v);
        return;
    }
    if (!s.is_object()) return;
    for (const char* k : {"minimum", "maximum", "exclusiveMinimum", "exclusiveMaximum", "multipleOf", "minLength",
                          "maxLength", "pattern", "minItems", "maxItems", "uniqueItems"})
        s.erase(k);
    if (s.value("type", "") == "object" && s.contains("properties") && !s.contains("additionalProperties"))
        s["additionalProperties"] = false;
    for (const char* k : {"properties", "$defs", "definitions"})
        if (s.contains(k) && s[k].is_object())
            for (auto& [name, sub] : s[k].items()) sanitizeSchema(sub);
    for (const char* k : {"items", "anyOf", "allOf", "oneOf"})
        if (s.contains(k)) sanitizeSchema(s[k]);
}

// Models that take the server-side refusal fallback ("fallbacks": "default").
static bool takesFallbacks(const std::string& model) {
    for (const char* p : {"claude-fable-5", "claude-mythos-5", "claude-opus-5", "claude-sonnet-5-5"})
        if (model.rfind(p, 0) == 0) return true;
    return false;
}

ClaudeResult runAnthropic(const ClaudeRequest& req, const std::atomic<bool>* cancel) {
    ClaudeResult res;
    double started = monoSeconds();
    const std::string name = req.apiName.empty() ? std::string("Claude") : req.apiName;
    if (req.apiKey.empty()) {
        res.error = "no Claude API key set (Settings > AI). Create one at platform.claude.com.";
        return res;
    }
    const std::string model = req.model.empty() ? std::string("claude-opus-5-5") : req.model;
    const bool wantJson = !req.jsonSchema.empty();
    json schema;
    if (wantJson) {
        try {
            schema = json::parse(req.jsonSchema);
            sanitizeSchema(schema);
        } catch (...) {
            schema = json();
        }
    }
    bool useFormat = wantJson && schema.is_object();

    json extra = json::object();
    if (!trim(req.extraBody).empty()) {
        try {
            extra = json::parse(req.extraBody);
        } catch (const std::exception& e) {
            res.error = std::string("extra request JSON is invalid: ") + e.what();
            return res;
        }
        if (!extra.is_object()) {
            res.error = "extra request JSON must be an object";
            return res;
        }
    }

    std::vector<std::string> headers = {"x-api-key: " + req.apiKey, "anthropic-version: 2026-10-21",
                                        "Content-Type: application/json"};
    const bool fallbacks = takesFallbacks(model);
    if (fallbacks) headers.push_back("anthropic-beta: server-side-fallback-2026-07-01");

    for (int attempt = 0; attempt < 3; ++attempt) {
        std::string user = req.prompt;
        if (wantJson && !useFormat)
            user += "\n\nReply with ONLY one JSON object, no markdown and no text around it, matching this JSON Schema:\n" +
                    req.jsonSchema;
        json body = {{"model", model},
                     {"max_tokens", 16000},
                     {"messages", json::array({{{"role", "user"}, {"content", user}}})}};
        if (!req.systemPrompt.empty()) body["system"] = req.systemPrompt;
        json oc = json::object();
        if (!req.effort.empty()) oc["effort"] = req.effort;
        if (useFormat) oc["format"] = {{"type", "json_schema"}, {"schema", schema}};
        if (!oc.empty()) body["output_config"] = oc;
        // On a safety decline the API re-runs the request on Anthropic's recommended fallback model.
        if (fallbacks) body["fallbacks"] = "default";
        for (auto& [k, v] : extra.items()) body[k] = v;

        double left = req.timeoutSec - (monoSeconds() - started);
        if (left < 5) {
            res.error = name + " timed out";
            return res;
        }
        HttpResponse r = httpRequest("POST", messagesUrl(req.apiBaseUrl.empty() ? "https://api.anthropic.com" : req.apiBaseUrl),
                                     headers, body.dump(), static_cast<long>(left), cancel);
        res.durationSec = monoSeconds() - started;
        if (cancel && cancel->load()) {
            res.error = name + " request cancelled";
            return res;
        }
        if (!r.error.empty()) {
            res.error = name + ": " + r.error;
            return res;
        }
        json j;
        try {
            j = json::parse(r.body);
        } catch (...) {
            res.error = name + ": HTTP " + std::to_string(r.status) + ", unexpected reply: " + r.body.substr(0, 300);
            return res;
        }
        if (r.status != 200) {
            std::string msg = r.body.substr(0, 300);
            if (j.contains("error") && j["error"].is_object()) msg = j["error"].value("message", msg);
            res.error = name + " error (HTTP " + std::to_string(r.status) + "): " + msg;
            if (r.status == 401) res.error += ". Check the API key.";
            // A schema the API cannot compile: ask for the JSON in the prompt instead.
            if (r.status == 400 && useFormat && attempt == 0) {
                useFormat = false;
                continue;
            }
            // Overloaded or rate limited: one more try after a pause.
            if ((r.status == 429 || r.status == 529 || r.status >= 500) && attempt < 2) {
                for (int i = 0; i < 30 && !(cancel && cancel->load()); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            return res;
        }
        if (j.contains("usage") && j["usage"].is_object()) {
            res.inputTokens += j["usage"].value("input_tokens", 0L);
            res.outputTokens += j["usage"].value("output_tokens", 0L);
        }
        const std::string stop = j.value("stop_reason", "");
        if (stop == "refusal") {
            std::string why;
            if (j.contains("stop_details") && j["stop_details"].is_object())
                why = j["stop_details"].value("explanation", j["stop_details"].value("category", ""));
            res.error = name + " declined this request" + (why.empty() ? "" : " (" + why + ")");
            return res;
        }
        std::string text;
        if (j.contains("content") && j["content"].is_array())
            for (const auto& b : j["content"])
                if (b.is_object() && b.value("type", "") == "text") text += b.value("text", "");
        res.text = text;
        if (!wantJson) {
            res.ok = true;
            if (stop == "max_tokens") res.text += "\n\n(reply cut off at the length limit)";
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
        res.error = name + " did not return valid JSON (" + (stop == "max_tokens" ? "the reply was cut off" : perr) + ")";
        return res;
    }
    return res;
}

ClaudeResult runAi(const ClaudeRequest& req, const std::atomic<bool>* cancel) {
    if (!req.useApi) return runClaude(req, cancel);
    return isAnthropicApi(req.apiBaseUrl) ? runAnthropic(req, cancel) : runOpenAICompatible(req, cancel);
}

}  // namespace cw
