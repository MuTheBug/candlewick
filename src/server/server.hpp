// The VPS server: the same engine as the Android app, running all the time on
// the user's own server, with the phone as a remote control and screen.
//
//   GET  /v1/hello            who and how the server is
//   POST /v1/call             one engine command (the phone's Repo.call), JSON in and out;
//                             with X-Request-Id a retried command runs once
//   GET  /v1/sync             long poll: the app's state and chart when they change,
//                             the chart as changes from the frame the phone has
//   GET  /v1/events           long poll: trades, problems and daily summaries, for
//                             the phone's notifications, plus a one-line status
//   POST /v1/import           a phone's setup (settings, keys, strategies, trading on/off);
//                             the engine then restarts with it
//
// Every request needs the access token from the pairing code.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "server/https.hpp"
#include "server/identity.hpp"

namespace cw::server {

constexpr const char* kServerVersion = "0.14.0";

class Server {
public:
    Server(Identity id, std::string dataRoot, std::vector<std::string> argv);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    Response handle(const Request& r);
    void start();
    void stop();
    void setExchangeStatus(const std::string& s);

private:
    bool authorized(const Request& r, Response& deny);
    Response hello();
    Response call(const Request& r);
    Response sync(const Request& r);
    Response events(const Request& r);
    Response importSetup(const Request& r);

    void publisher();
    void refreshState();
    void refreshChart();
    std::string summaryJson();

    Identity id_;
    std::string root_;
    std::vector<std::string> argv_;
    double started_ = 0;

    std::mutex mu_;
    std::condition_variable cv_;
    std::string state_, stateHash_;
    double stateAt_ = -1e9;
    int64_t chartVersion_ = 0;
    std::string chartHeader_;
    std::shared_ptr<const std::vector<double>> chartData_;
    std::deque<std::pair<int64_t, std::shared_ptr<const std::vector<double>>>> sent_;  // frames phones have
    double lastActivity_ = -1e9, lastChartWanted_ = -1e9;
    std::string exchange_ = "checking";
    std::atomic<bool> quit_{false}, restarting_{false};
    std::thread pub_;

    std::mutex authMu_;
    struct Failures {
        int count = 0;
        double since = 0;
    };
    std::map<std::string, Failures> failures_;

    std::mutex callsMu_;
    struct Call {
        std::shared_future<std::string> answer;
        double at = 0;
    };
    std::map<std::string, Call> calls_;
};

// The machine's own address for the pairing code: a public IPv4 when it has one.
std::string guessAddress(bool* isPublic);

}  // namespace cw::server
