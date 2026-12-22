// Pure JSON -> struct conversions for Bybit V5 payloads. Kept free of any
// network code so the unit tests can feed them recorded responses.
#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace cw::bybit {

using json = nlohmann::json;

// Reads a field that Bybit sends as a decimal string (or occasionally a
// number). Missing or empty fields give 0.
double num(const json& obj, const char* key);
std::string str(const json& obj, const char* key);

// /v5/market/kline result.list (newest first) -> candles, oldest first.
std::vector<Candle> parseKlineList(const json& list);

// /v5/market/premium-index-price-kline result.list (newest first) -> (start, mean of open, high, low and close), oldest first.
std::vector<std::pair<double, double>> parsePremiumList(const json& list);

// One element of a WebSocket kline push. `confirm` is true when the bar closed.
Candle parseWsKline(const json& item, bool* confirm);

Instrument parseInstrument(const json& item);

// Applies the fields present in `item` to `t`. Linear tickers arrive as a
// snapshot followed by deltas that only carry the changed fields, so this
// merges instead of overwriting.
void mergeTicker(const json& item, Ticker& t);

// Signature payload as defined by Bybit V5:
//   timestamp + apiKey + recvWindow + (queryString for GET | jsonBody for POST)
std::string signPayload(const std::string& timestamp, const std::string& apiKey,
                        const std::string& recvWindow, const std::string& paramsOrBody);

}  // namespace cw::bybit
