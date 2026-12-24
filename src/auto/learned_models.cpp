// The numbers the learned engine came by, and what they say of a coin.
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

}  // namespace

double Trees::sum(uint32_t first, uint32_t last, const float* x) const {
    double s = 0;
    for (uint32_t t = first; t < last; ++t) {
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
        s += leaves_[tree.leaf + static_cast<uint32_t>(~at)];
    }
    return s;
}

bool Trees::add(const std::string& b, size_t& at, size_t end, const std::vector<uint8_t>& reading) {
    Numbers in{b, at, end};
    const uint32_t leaves = in.get<uint8_t>();
    if (leaves == 0 || leaves > 127) return false;
    trees_.push_back({static_cast<uint32_t>(nodes_.size()), static_cast<uint32_t>(leaves_.size()), leaves});
    for (uint32_t i = 0; i + 1 < leaves; ++i) {
        Node n = in.get<Node>();
        for (const int c : {static_cast<int>(n.left), static_cast<int>(n.right)})
            if (c >= 0 ? c <= static_cast<int>(i) || c + 1 >= static_cast<int>(leaves) : ~c >= static_cast<int>(leaves)) return false;
        if (n.input >= reading.size()) return false;
        n.input = reading[n.input];
        nodes_.push_back(n);
    }
    for (uint32_t i = 0; i < leaves; ++i) leaves_.push_back(in.get<float>());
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
    if (b.size() < 32 || b.compare(0, 8, "CWLEARN3") != 0) return nullptr;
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
        const uint32_t trees = in.get<uint32_t>(), first = m->trees_.size();
        for (uint32_t t = 0; t < trees && in.fine; ++t)
            if (!m->trees_.add(b, in.at, in.end, m->reading_)) return nullptr;
        m->groups_.push_back({weight, first, m->trees_.size()});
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
    if (!in.fine || nets == 0 || nets > 64 || same + own != inputs || m->h1_ == 0 || m->h1_ > 4096 || m->h2_ == 0 || m->h2_ > 4096) return nullptr;
    if (!shapes(same, m->same_)) return nullptr;
    for (uint32_t i = 0; i < own; ++i) {
        const uint8_t input = in.get<uint8_t>();
        if (input >= inputs) return nullptr;
        m->own_.push_back(m->reading_[input]);
    }
    for (uint32_t i = 0; i < nets && in.fine; ++i) {
        Net n;
        n.a = in.floats(inputs * m->h1_);
        n.ab = in.floats(m->h1_);
        n.b = in.floats(2 * m->h1_ * m->h2_);
        n.bb = in.floats(m->h2_);
        n.c = in.floats(m->h2_);
        n.cb = in.floats(1);
        m->nets_.push_back(std::move(n));
    }
    const uint32_t looks = in.get<uint32_t>();
    if (!in.fine || looks > inputs || !shapes(looks, m->look_)) return nullptr;
    m->usual_ = in.floats(4 * static_cast<size_t>(looks));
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

std::vector<double> Models::forecast(const std::vector<const float*>& rows) const {
    const size_t n = rows.size(), width = same_.size() + own_.size(), H1 = h1_, H2 = h2_;
    std::vector<double> out(n, 0.0);
    if (n == 0) return out;
    // What the networks see: what is the same for all coins on a normal shape, by its place among the values it was
    // fitted on; the rest by its place among the coins of the hour (-1 to 1). In the middle when it is not known.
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
    const auto wake = [](std::vector<float>& x) {
        for (float& v : x) v = v / (1 + std::exp(-v));
    };
    // y += v * x
    const auto along = [](float* __restrict y, float v, const float* __restrict x, size_t k) {
        for (size_t i = 0; i < k; ++i) y[i] += v * x[i];
    };
    std::vector<float> h(H1), all(n * H1), mean(H1), base(H2), top(H2);
    for (const Net& net : nets_) {
        std::fill(mean.begin(), mean.end(), 0.f);
        for (size_t r = 0; r < n; ++r) {
            h = net.ab;
            for (size_t i = 0; i < width; ++i)
                if (const float v = seen[r * width + i]; v != 0) along(h.data(), v, net.a.data() + i * H1, H1);
            wake(h);
            std::copy(h.begin(), h.end(), all.begin() + static_cast<long>(r * H1));
            along(mean.data(), 1.f / static_cast<float>(n), h.data(), H1);
        }
        // Every coin sees the mean of the field.
        base = net.bb;
        for (size_t i = 0; i < H1; ++i) along(base.data(), mean[i], net.b.data() + (H1 + i) * H2, H2);
        for (size_t r = 0; r < n; ++r) {
            top = base;
            for (size_t i = 0; i < H1; ++i) along(top.data(), all[r * H1 + i], net.b.data() + i * H2, H2);
            wake(top);
            double y = net.cb[0];
            for (size_t i = 0; i < H2; ++i) y += static_cast<double>(top[i]) * net.c[i];
            out[r] += y;
        }
    }
    for (size_t r = 0; r < n; ++r)
        for (const Group& g : groups_) out[r] += trees_.sum(g.first, g.last, rows[r]) * g.weight;
    return out;
}

void Models::look(const std::vector<const float*>& rows, std::vector<float>& middle, std::vector<float>& width) const {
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
