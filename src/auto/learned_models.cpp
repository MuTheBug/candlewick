// The numbers the learned engine came by, what they say of a coin, and how they learn from what became of it.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "auto/learned_parts.hpp"
#include "core/util.hpp"

namespace cw::learned {

using namespace parts;

namespace {

#include "auto/learned_full.inc"
#include "auto/learned_plain.inc"

// The numbers of a model file, one after the other.
struct Numbers {
    const std::string& b;
    size_t at, end;
    bool fine = true;
    template <class T>
    T get() {
        T v{};
        if (!fine || end - at < sizeof v) {
            fine = false;
            return v;
        }
        std::memcpy(&v, b.data() + at, sizeof v);
        at += sizeof v;
        return v;
    }
    std::vector<float> floats(size_t n) {
        std::vector<float> v;
        if (!fine || (end - at) / sizeof(float) < n) {
            fine = false;
            return v;
        }
        v.resize(n);
        if (n) std::memcpy(v.data(), b.data() + at, n * sizeof(float));
        at += n * sizeof(float);
        return v;
    }
    std::string text() {
        const size_t n = get<uint8_t>();
        if (!fine || end - at < n) {
            fine = false;
            return {};
        }
        at += n;
        return b.substr(at - n, n);
    }
};

uint32_t crc32(const char* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= static_cast<uint8_t>(p[i]);
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// The q-th quantile, between its two neighbours as numpy does it.
double quantile(std::vector<float>& v, double q) {
    const double at = q * static_cast<double>(v.size() - 1);
    const auto lo = static_cast<long>(at);
    std::nth_element(v.begin(), v.begin() + lo, v.end());
    const double a = v[static_cast<size_t>(lo)];
    const double b = lo + 1 < static_cast<long>(v.size()) ? *std::min_element(v.begin() + lo + 1, v.end()) : a;
    return a + (b - a) * (at - static_cast<double>(lo));
}

// As they still count as looking like the numbers learned from: so far outside the quarters since 2022.
constexpr double kSlack = 0.5, kWidth = 1.5;

// ---- Learning (strategy/learn3.py, PROTOCOL16.md).
constexpr size_t kFew = 10;      // no lesson from fewer coins
constexpr double kEta = 1e-5;    // how far a leaf moves for an error of one usual size
constexpr double kCap = 0.1;     // no lesson moves the forecasts it is about by more than this share of their errors
constexpr double kStep = 1e-4;   // how far a weight of a network moves at a time,
constexpr uint32_t kWarm = 100;  // after so many steps; less before
constexpr double kSlope = 0.9, kSize = 0.999;  // how much of what is usual of a weight's gradient, and of its square, stays

// y += v * x
void along(float* __restrict y, float v, const float* __restrict x, size_t k) {
    for (size_t i = 0; i < k; ++i) y[i] += v * x[i];
}
float gate(float v) { return 1 / (1 + std::exp(-v)); }
// How steep v * gate(v) is.
float steep(float v) {
    const float g = gate(v);
    return g * (1 + v * (1 - g));
}

}  // namespace

bool Mind::sound() const {
    for (const auto* v : {&leaves, &weights, &slope, &size})
        for (const float x : *v)
            if (!(std::fabs(x) < 1e6f)) return false;
    return true;
}

uint32_t Trees::leaf(uint32_t t, const float* x) const {
    const Tree& tree = trees_[t];
    const Node* nodes = nodes_.data() + tree.node;
    int at = tree.leaves > 1 ? 0 : ~0;
    while (at >= 0) {
        const Node& n = nodes[at];
        float v = x[n.input];
        const int missing = n.flags >> 1;
        if (std::isnan(v) && missing != 2) v = 0;
        const bool gone = missing == 2 ? std::isnan(v) : missing == 1 && std::fabs(v) <= 1e-35f;
        at = (gone ? (n.flags & 1) != 0 : v <= n.threshold) ? n.left : n.right;
    }
    return tree.leaf + static_cast<uint32_t>(~at);
}

bool Trees::add(const std::string& b, size_t& at, size_t end, const std::vector<uint8_t>& reading, std::vector<float>& values) {
    Numbers in{b, at, end};
    const uint32_t leaves = in.get<uint8_t>();
    if (leaves == 0 || leaves > 127) return false;
    trees_.push_back({static_cast<uint32_t>(nodes_.size()), static_cast<uint32_t>(values.size()), leaves});
    for (uint32_t i = 0; i + 1 < leaves; ++i) {
        Node n = in.get<Node>();
        for (const int c : {static_cast<int>(n.left), static_cast<int>(n.right)})
            if (c >= 0 ? c <= static_cast<int>(i) || c + 1 >= static_cast<int>(leaves) : ~c >= static_cast<int>(leaves)) return false;
        if (n.input >= reading.size()) return false;
        n.input = reading[n.input];
        nodes_.push_back(n);
    }
    for (uint32_t i = 0; i < leaves; ++i) values.push_back(in.get<float>());
    at = in.at;
    return in.fine;
}

double Models::Shape::at(double v) const {
    if (x.size() < 2) return 0;
    const auto hi = static_cast<size_t>(std::upper_bound(x.begin(), x.end(), v, [](double a, float b) { return a < b; }) - x.begin());
    if (hi == 0) return y.front();
    if (hi == x.size()) return y.back();
    return y[hi - 1] + (static_cast<double>(y[hi]) - y[hi - 1]) / (static_cast<double>(x[hi]) - x[hi - 1]) * (v - x[hi - 1]);
}

std::shared_ptr<const Models> Models::parse(const std::string& b) {
    if (b.size() < 32 || b.compare(0, 8, "CWLEARN4") != 0) return nullptr;
    auto m = std::make_shared<Models>();
    std::memcpy(&m->mark_, b.data() + b.size() - 4, 4);
    if (m->mark_ != crc32(b.data(), b.size() - 4)) return nullptr;
    Numbers in{b, 8, b.size() - 4};
    m->learnedTo_ = static_cast<double>(in.get<int64_t>());
    const uint32_t inputs = in.get<uint32_t>();
    if (inputs == 0 || inputs > kReadings) return nullptr;
    for (uint32_t i = 0; i < inputs && in.fine; ++i) {
        const std::string name = in.text();
        const auto it = std::find_if(kNames.begin(), kNames.end(), [&](const char* x) { return name == x; });
        if (it == kNames.end()) return nullptr;
        m->reading_.push_back(static_cast<uint8_t>(it - kNames.begin()));
    }
    const uint32_t groups = in.get<uint32_t>();
    if (groups == 0 || groups > 64) return nullptr;
    for (uint32_t g = 0; g < groups && in.fine; ++g) {
        const double weight = in.get<double>();
        const int hours = in.get<uint8_t>();
        const uint32_t trees = in.get<uint32_t>(), first = m->trees_.size();
        if (hours > kLongest) return nullptr;
        for (uint32_t t = 0; t < trees && in.fine; ++t)
            if (!m->trees_.add(b, in.at, in.end, m->reading_, m->fitted_.leaves)) return nullptr;
        m->groups_.push_back({weight, hours, first, m->trees_.size()});
    }
    const auto shapes = [&](uint32_t count, std::vector<Shape>& out) {
        for (uint32_t i = 0; i < count && in.fine; ++i) {
            const uint32_t input = in.get<uint8_t>(), k = in.get<uint32_t>();
            if (input >= inputs || k > 4096) return false;
            Shape s{m->reading_[input], in.floats(k), {}};
            s.y = in.floats(k);
            for (size_t z = 1; z < s.x.size(); ++z)
                if (!(s.x[z] > s.x[z - 1])) return false;
            out.push_back(std::move(s));
        }
        return in.fine;
    };
    const uint32_t nets = in.get<uint32_t>(), same = in.get<uint32_t>(), own = in.get<uint32_t>();
    m->h1_ = in.get<uint32_t>();
    m->h2_ = in.get<uint32_t>();
    m->nets_ = nets;
    const uint32_t outputs = in.get<uint32_t>();
    if (!in.fine || nets == 0 || nets > 64 || same + own != inputs || m->h1_ == 0 || m->h1_ > 4096 || m->h2_ == 0 || m->h2_ > 4096 || outputs == 0 || outputs > 64) return nullptr;
    for (uint32_t i = 0; i < outputs && in.fine; ++i) {
        Output o{in.get<uint8_t>(), in.get<float>(), 0};
        o.weight = in.get<double>();
        if (o.hours == 0 || o.hours > kLongest || !(o.unit > 0)) return nullptr;
        m->outputs_.push_back(o);
    }
    if (!shapes(same, m->same_)) return nullptr;
    for (uint32_t i = 0; i < own; ++i) {
        const uint8_t input = in.get<uint8_t>();
        if (input >= inputs) return nullptr;
        m->own_.push_back(m->reading_[input]);
    }
    m->fitted_.weights = in.floats(nets * m->netSize());
    const uint32_t looks = in.get<uint32_t>();
    if (!in.fine || looks > inputs || !shapes(looks, m->look_)) return nullptr;
    m->usual_ = in.floats(4 * static_cast<size_t>(looks));
    m->begin();
    return in.fine && in.at == in.end ? m : nullptr;
}

std::shared_ptr<const Models> Models::full() {
    static const std::shared_ptr<const Models> one = parse(std::string(reinterpret_cast<const char*>(kFullWords), kFullBytes));
    return one;
}
std::shared_ptr<const Models> Models::plain() {
    static const std::shared_ptr<const Models> one = parse(std::string(reinterpret_cast<const char*>(kPlainWords), kPlainBytes));
    return one;
}

// They learn from the first hour on whose outcomes the fit has not seen.
void Models::begin() {
    fitted_.at = static_cast<long>(std::floor(learnedTo_ / 3600 + 1e-6)) - 1;
    fitted_.slope.assign(fitted_.weights.size(), 0.f);
    fitted_.size = fitted_.slope;
}

std::shared_ptr<const Models> Models::dated(double to) const {
    auto m = std::make_shared<Models>(*this);
    m->learnedTo_ = to;
    m->mark_ ^= static_cast<uint32_t>(to);
    m->begin();
    return m;
}

std::vector<int> Models::lessons() const {
    std::vector<int> h;
    for (const Group& g : groups_)
        if (g.hours > 0 && std::find(h.begin(), h.end(), g.hours) == h.end()) h.push_back(g.hours);
    return h;
}

std::vector<int> Models::outcomes() const {
    std::vector<int> h;
    for (const Output& o : outputs_) h.push_back(o.hours);
    return h;
}

// ---- The trees.

std::vector<double> Models::trees(const Rows& rows, const Mind& mind) const {
    std::vector<double> out(rows.size(), 0.0);
    for (size_t r = 0; r < rows.size(); ++r)
        for (const Group& g : groups_) {
            double s = 0;
            for (uint32_t t = g.first; t < g.last; ++t) s += mind.leaves[trees_.leaf(t, rows[r])];
            out[r] += s * g.weight;
        }
    return out;
}

// Every leaf that spoke moves by a share of the errors of its coins. The error that all coins of the hour have in common is
// left out: what is traded is the difference between them.
void Models::teachTrees(int hours, const Rows& rows, const std::vector<float>& became, Mind& mind) const {
    std::vector<uint32_t> known;
    for (uint32_t r = 0; r < rows.size(); ++r)
        if (std::isfinite(became[r])) known.push_back(r);
    if (known.size() < kFew) return;
    for (const Group& g : groups_) {
        if (g.hours != hours || g.first == g.last) continue;
        const size_t trees = g.last - g.first;
        std::vector<uint32_t> spoke(known.size() * trees);
        std::vector<double> error(known.size());
        double mean = 0, all = 0, own = 0;
        uint32_t low = ~0u, high = 0;
        for (size_t i = 0; i < known.size(); ++i) {
            double s = 0;
            for (size_t t = 0; t < trees; ++t) {
                const uint32_t leaf = spoke[i * trees + t] = trees_.leaf(g.first + static_cast<uint32_t>(t), rows[known[i]]);
                s += mind.leaves[leaf];
                low = std::min(low, leaf);
                high = std::max(high, leaf);
            }
            error[i] = became[known[i]] - s;
            mean += error[i] / static_cast<double>(known.size());
        }
        std::vector<double> sum(high - low + 1, 0.0);
        for (size_t i = 0; i < known.size(); ++i) {
            error[i] -= mean;
            all += error[i] * error[i];
            for (size_t t = 0; t < trees; ++t) sum[spoke[i * trees + t] - low] += error[i];
        }
        for (const double x : sum) own += x * x;
        const double moved = kEta * own / std::max(all, 1e-12);  // the forecasts of its own coins, as a share of their errors
        const double step = kEta * std::min(1.0, kCap / std::max(moved, 1e-12));
        for (size_t i = 0; i < sum.size(); ++i) mind.leaves[low + i] += static_cast<float>(step * sum[i]);
    }
}

// ---- The networks.

struct Models::Pass {
    std::vector<float> a, h, mean, b, t, out;  // before and after each layer, coin by coin; the mean of the field; what comes out
};

size_t Models::netSize() const { return (reading_.size() + 1) * h1_ + (2 * h1_ + 1) * h2_ + (h2_ + 1) * outputs_.size(); }

template <class T>
Models::Net<T> Models::net(T* all, size_t which) const {
    Net<T> n;
    n.a = all + which * netSize();
    n.ab = n.a + reading_.size() * h1_;
    n.b = n.ab + h1_;
    n.bb = n.b + 2 * h1_ * h2_;
    n.c = n.bb + h2_;
    n.cb = n.c + h2_ * outputs_.size();
    return n;
}

// What the networks see: what is the same for all coins on a normal shape, by its place among the values it was fitted on;
// the rest by its place among the coins of the hour (-1 to 1). In the middle when it is not known.
std::vector<float> Models::seen(const Rows& rows) const {
    const size_t n = rows.size(), width = reading_.size();
    std::vector<float> seen(n * width, 0.f);
    for (size_t j = 0; j < same_.size(); ++j)
        for (size_t r = 0; r < n; ++r)
            if (const double v = rows[r][same_[j].reading]; std::isfinite(v)) seen[r * width + j] = static_cast<float>(same_[j].at(v));
    std::vector<std::pair<float, uint32_t>> order;
    for (size_t q = 0; q < own_.size(); ++q) {
        order.clear();
        for (size_t r = 0; r < n; ++r)
            if (const float v = rows[r][own_[q]]; !std::isnan(v)) order.push_back({v, static_cast<uint32_t>(r)});
        std::sort(order.begin(), order.end());
        for (size_t a = 0, b = 0; a < order.size(); a = b) {
            while (b < order.size() && order[b].first == order[a].first) ++b;
            const double rank = static_cast<double>(a + 1 + b) / 2 / static_cast<double>(order.size());  // ties share their mean rank
            for (size_t z = a; z < b; ++z) seen[order[z].second * width + same_.size() + q] = static_cast<float>((rank - 0.5) * 2);
        }
    }
    return seen;
}

void Models::run(const Net<const float>& w, const std::vector<float>& seen, size_t n, Pass& p) const {
    const size_t width = reading_.size(), H1 = h1_, H2 = h2_, K = outputs_.size();
    p.a.resize(n * H1);
    p.h.resize(n * H1);
    p.mean.assign(H1, 0.f);
    for (size_t r = 0; r < n; ++r) {
        float *a = p.a.data() + r * H1, *h = p.h.data() + r * H1;
        std::copy(w.ab, w.ab + H1, a);
        for (size_t i = 0; i < width; ++i)
            if (const float v = seen[r * width + i]; v != 0) along(a, v, w.a + i * H1, H1);
        for (size_t i = 0; i < H1; ++i) h[i] = a[i] * gate(a[i]);
        along(p.mean.data(), 1.f / static_cast<float>(n), h, H1);
    }
    // Every coin sees the mean of the field.
    std::vector<float> base(w.bb, w.bb + H2);
    for (size_t i = 0; i < H1; ++i) along(base.data(), p.mean[i], w.b + (H1 + i) * H2, H2);
    p.b.resize(n * H2);
    p.t.resize(n * H2);
    p.out.resize(n * K);
    for (size_t r = 0; r < n; ++r) {
        float *b = p.b.data() + r * H2, *t = p.t.data() + r * H2, *out = p.out.data() + r * K;
        std::copy(base.begin(), base.end(), b);
        for (size_t i = 0; i < H1; ++i) along(b, p.h[r * H1 + i], w.b + i * H2, H2);
        for (size_t i = 0; i < H2; ++i) t[i] = b[i] * gate(b[i]);
        std::copy(w.cb, w.cb + K, out);
        for (size_t i = 0; i < H2; ++i) along(out, t[i], w.c + i * K, K);
    }
}

std::vector<double> Models::networks(const Rows& rows, const Mind& mind) const {
    const size_t n = rows.size(), K = outputs_.size();
    std::vector<double> out(n, 0.0);
    if (n == 0) return out;
    const std::vector<float> in = seen(rows);
    Pass p;
    for (size_t q = 0; q < nets_; ++q) {
        run(net(mind.weights.data(), q), in, n, p);
        for (size_t r = 0; r < n; ++r)
            for (size_t k = 0; k < K; ++k) out[r] += static_cast<double>(p.out[r * K + k]) * outputs_[k].unit * outputs_[k].weight;
    }
    return out;
}

std::vector<double> Models::forecast(const Rows& rows) const {
    std::vector<double> out = networks(rows, fitted_), more = trees(rows, fitted_);
    for (size_t r = 0; r < out.size(); ++r) out[r] += more[r];
    return out;
}

// One step of each network towards what would have been right, each weight's step measured by its usual gradient (Adam).
void Models::teachNetworks(const Rows& rows, const std::vector<std::vector<float>>& became, Mind& mind) const {
    const size_t n = rows.size(), width = reading_.size(), H1 = h1_, H2 = h2_, K = outputs_.size();
    size_t known = 0;
    for (const auto& b : became)
        for (const float x : b) known += std::isfinite(x);
    if (known < kFew * K) return;
    const std::vector<float> in = seen(rows);
    ++mind.steps;
    const double k = mind.steps;
    const auto step = static_cast<float>(kStep * std::min(k / kWarm, 1.0) / (1 - std::pow(kSlope, k)));
    const auto usual = static_cast<float>(1 / (1 - std::pow(kSize, k)));
    Pass p;
    std::vector<float> grown(netSize()), e(K), d1(H1), sum(H2), field(H1), top(n * H2);
    for (size_t q = 0; q < nets_; ++q) {
        const Net<const float> w = net<const float>(mind.weights.data(), q);
        run(w, in, n, p);
        std::fill(grown.begin(), grown.end(), 0.f);
        const Net<float> g = net(grown.data(), 0);
        // The gradient of the mean square of the errors, from the last layer to the first.
        std::fill(sum.begin(), sum.end(), 0.f);
        for (size_t r = 0; r < n; ++r) {
            for (size_t i = 0; i < K; ++i) {
                const float y = became[i][r];
                e[i] = std::isfinite(y) ? 2 * (p.out[r * K + i] - y / outputs_[i].unit) / static_cast<float>(known) : 0.f;
                g.cb[i] += e[i];
            }
            const float *b = p.b.data() + r * H2, *t = p.t.data() + r * H2, *h = p.h.data() + r * H1;
            float* d = top.data() + r * H2;
            for (size_t i = 0; i < H2; ++i) {
                float x = 0;
                for (size_t o = 0; o < K; ++o) {
                    g.c[i * K + o] += t[i] * e[o];
                    x += e[o] * w.c[i * K + o];
                }
                d[i] = x * steep(b[i]);
                sum[i] += d[i];
            }
            for (size_t i = 0; i < H1; ++i) along(g.b + i * H2, h[i], d, H2);
        }
        std::copy(sum.begin(), sum.end(), g.bb);
        for (size_t i = 0; i < H1; ++i) {
            along(g.b + (H1 + i) * H2, p.mean[i], sum.data(), H2);
            float x = 0;
            for (size_t o = 0; o < H2; ++o) x += sum[o] * w.b[(H1 + i) * H2 + o];
            field[i] = x / static_cast<float>(n);  // by way of the mean every coin sees
        }
        for (size_t r = 0; r < n; ++r) {
            const float *a = p.a.data() + r * H1, *d = top.data() + r * H2;
            for (size_t i = 0; i < H1; ++i) {
                float x = field[i];
                for (size_t o = 0; o < H2; ++o) x += d[o] * w.b[i * H2 + o];
                d1[i] = x * steep(a[i]);
                g.ab[i] += d1[i];
            }
            for (size_t i = 0; i < width; ++i)
                if (const float v = in[r * width + i]; v != 0) along(g.a + i * H1, v, d1.data(), H1);
        }
        float *x = mind.weights.data() + q * netSize(), *slope = mind.slope.data() + q * netSize(), *size = mind.size.data() + q * netSize();
        for (size_t i = 0; i < grown.size(); ++i) {
            slope[i] = static_cast<float>(kSlope) * slope[i] + static_cast<float>(1 - kSlope) * grown[i];
            size[i] = static_cast<float>(kSize) * size[i] + static_cast<float>(1 - kSize) * grown[i] * grown[i];
            x[i] -= step * slope[i] / (std::sqrt(size[i] * usual) + 1e-8f);
        }
    }
}

void Models::look(const Rows& rows, std::vector<float>& middle, std::vector<float>& width) const {
    middle.assign(look_.size(), static_cast<float>(kNaN));
    width = middle;
    std::vector<float> v;
    for (size_t j = 0; j < look_.size(); ++j) {
        v.clear();
        for (const float* x : rows)
            if (const double y = x[look_[j].reading]; std::isfinite(y)) v.push_back(static_cast<float>(look_[j].at(y)));
        if (v.size() < 5) continue;
        middle[j] = static_cast<float>(quantile(v, 0.5));
        width[j] = static_cast<float>(quantile(v, 0.9) - quantile(v, 0.1));
    }
}

int Models::odd(const std::vector<double>& middle, const std::vector<double>& width) const {
    const size_t n = look_.size();
    int odd = 0;
    for (size_t i = 0; i < n; ++i)
        odd += !(middle.at(i) >= usual_[i] - kSlack && middle[i] <= usual_[n + i] + kSlack && width.at(i) >= usual_[2 * n + i] / kWidth &&
                 width[i] <= usual_[3 * n + i] * kWidth);
    return odd;
}

}  // namespace cw::learned
