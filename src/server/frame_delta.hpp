// Chart frames as changes, for phones on slow connections.
//
// A chart frame is one array of numbers (bars, indicator lines, ...). Most
// updates change a few numbers at the end of each series (the forming bar), a
// new bar shifts every series after the first by one place, and loading older
// history inserts numbers at the start of each. Sending the whole array every
// time would cost a slow phone hundreds of kilobytes a second, so the server
// sends the new array as copies of runs the phone already has (from the frame
// it last received) plus the numbers that are new: the rsync idea, with a
// rolling hash over blocks of numbers, which finds the runs wherever they
// moved. Numbers are compared bit for bit, so rebuilding is exact.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cw::server {

struct Delta {
    struct Op {
        bool copy = false;  // copy `n` numbers from the old array at `at`; else take `n` new numbers
        uint32_t at = 0;    // copy: offset in the old array; new numbers: offset in `values`
        uint32_t n = 0;
    };
    std::vector<Op> ops;
    std::vector<double> values;  // the new numbers, in order
};

Delta diff(const std::vector<double>& oldData, const std::vector<double>& newData);
// Rebuilds the new array (the phone does the same in Kotlin); empty on a bad delta.
std::vector<double> apply(const std::vector<double>& oldData, const Delta& d, bool* ok = nullptr);

// Wire format (little-endian), appended to `out`:
//   u32 opCount, then per op: u8 kind (0 copy, 1 new numbers), u32 n, and
//   for a copy u32 offset, for new numbers n x f64.
void encode(const Delta& d, std::string& out);
// The whole array: n x f64.
void encodeFull(const std::vector<double>& data, std::string& out);

void putU32(std::string& out, uint32_t v);
void putU64(std::string& out, uint64_t v);
void putF64(std::string& out, double v);

}  // namespace cw::server
