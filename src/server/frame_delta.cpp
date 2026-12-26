#include "server/frame_delta.hpp"

#include <cstring>
#include <unordered_map>

namespace cw::server {

namespace {

constexpr size_t kBlock = 8;                       // numbers per block (64 bytes)
constexpr uint64_t kPrime = 0x100000001B3ULL;      // FNV-1a's prime: odd, mixes well enough for a rolling hash

uint64_t bits(double d) {
    uint64_t u;
    std::memcpy(&u, &d, sizeof u);
    return u;
}

uint64_t mix(uint64_t x) {  // splitmix64 finalizer: spreads the rolling hash over the table
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

uint64_t hashAt(const std::vector<double>& v, size_t i) {
    uint64_t h = 0;
    for (size_t j = 0; j < kBlock; ++j) h = h * kPrime + bits(v[i + j]);
    return h;
}

}  // namespace

Delta diff(const std::vector<double>& a, const std::vector<double>& b) {
    Delta d;
    const size_t n = b.size();
    auto literal = [&](size_t from, size_t to) {
        if (to <= from) return;
        Delta::Op op;
        op.copy = false;
        op.at = static_cast<uint32_t>(d.values.size());
        op.n = static_cast<uint32_t>(to - from);
        d.values.insert(d.values.end(), b.begin() + static_cast<std::ptrdiff_t>(from), b.begin() + static_cast<std::ptrdiff_t>(to));
        d.ops.push_back(op);
    };
    auto copy = [&](size_t at, size_t count) {
        if (!d.ops.empty() && d.ops.back().copy && d.ops.back().at + d.ops.back().n == at) {
            d.ops.back().n += static_cast<uint32_t>(count);  // one longer run
            return;
        }
        Delta::Op op;
        op.copy = true;
        op.at = static_cast<uint32_t>(at);
        op.n = static_cast<uint32_t>(count);
        d.ops.push_back(op);
    };
    if (a.size() < kBlock || n < kBlock) {
        literal(0, n);
        return d;
    }
    // Blocks of the old array at multiples of kBlock; the first one wins for repeated blocks.
    std::unordered_map<uint64_t, uint32_t> index;
    index.reserve(a.size() / kBlock * 2);
    for (size_t k = 0; k + kBlock <= a.size(); k += kBlock) index.emplace(mix(hashAt(a, k)), static_cast<uint32_t>(k));

    uint64_t top = 1;  // kPrime^(kBlock-1): weight of the number leaving the window
    for (size_t j = 1; j < kBlock; ++j) top *= kPrime;

    size_t i = 0, pending = 0;  // new numbers [pending, i) are not yet covered
    uint64_t h = hashAt(b, 0);
    while (i + kBlock <= n) {
        auto it = index.find(mix(h));
        if (it != index.end() && std::memcmp(&b[i], &a[it->second], kBlock * sizeof(double)) == 0) {
            size_t start = i, at = it->second;
            // Grow the run backwards into numbers not yet covered, then forwards.
            while (start > pending && at > 0 && bits(b[start - 1]) == bits(a[at - 1])) {
                --start;
                --at;
            }
            size_t end = i + kBlock, aEnd = it->second + kBlock;
            while (end < n && aEnd < a.size() && bits(b[end]) == bits(a[aEnd])) {
                ++end;
                ++aEnd;
            }
            literal(pending, start);
            copy(at, end - start);
            i = pending = end;
            if (i + kBlock <= n) h = hashAt(b, i);
            continue;
        }
        if (i + kBlock < n) h = (h - bits(b[i]) * top) * kPrime + bits(b[i + kBlock]);
        ++i;
    }
    literal(pending, n);
    return d;
}

std::vector<double> apply(const std::vector<double>& a, const Delta& d, bool* ok) {
    std::vector<double> out;
    if (ok) *ok = true;
    for (const auto& op : d.ops) {
        const std::vector<double>& src = op.copy ? a : d.values;
        if (static_cast<size_t>(op.at) + op.n > src.size()) {
            if (ok) *ok = false;
            return {};
        }
        out.insert(out.end(), src.begin() + op.at, src.begin() + op.at + op.n);
    }
    return out;
}

void putU32(std::string& out, uint32_t v) {
    for (int k = 0; k < 4; ++k) out += static_cast<char>((v >> (8 * k)) & 0xFF);
}

void putU64(std::string& out, uint64_t v) {
    for (int k = 0; k < 8; ++k) out += static_cast<char>((v >> (8 * k)) & 0xFF);
}

void putF64(std::string& out, double v) { putU64(out, bits(v)); }

void encode(const Delta& d, std::string& out) {
    putU32(out, static_cast<uint32_t>(d.ops.size()));
    for (const auto& op : d.ops) {
        out += static_cast<char>(op.copy ? 0 : 1);
        putU32(out, op.n);
        if (op.copy) {
            putU32(out, op.at);
        } else {
            for (uint32_t k = 0; k < op.n; ++k) putF64(out, d.values[op.at + k]);
        }
    }
}

void encodeFull(const std::vector<double>& data, std::string& out) {
    out.reserve(out.size() + data.size() * 8);
    for (double v : data) putF64(out, v);
}

}  // namespace cw::server
