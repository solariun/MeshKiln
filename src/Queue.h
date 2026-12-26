// MeshKiln - the shared queue. `queue.concurrent` models are made at a time; everyone sees
// the whole line.
// It is kept on disk, so a restart loses nothing. SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Library.h"

namespace mk {

struct Picture { std::string side, ext, data; };   // side: front back left right

struct Job {
    std::string id, name, by, owner, state, stage, error, model;  // state: waiting running done failed cancelled
    Values v;
    std::vector<std::pair<std::string, std::string> > pictures;   // side, file name
    long long created, started, finished;
    double progress;
    int together;                               // most models made at the same time during this run
    std::shared_ptr<std::atomic<bool> > cancel; // shared with the thread that makes it
    Job() : created(0), started(0), finished(0), progress(0), together(1), cancel(new std::atomic<bool>(false)) {}
};

class Queue {
public:
    Queue(Settings& s, Library& l);
    ~Queue();
    void start();
    void stop();   // running jobs go back to the front of the line
    std::string add(const std::string& name, const std::string& by, const std::string& owner, const Values& v,
                    const std::vector<Picture>& pics, std::string& err);
    Json list(const std::string& owner);
    // rights: may act on anybody's request
    bool cancel(const std::string& id, const std::string& owner, bool rights, std::string& err);
    bool toFront(const std::string& id, std::string& err);
    bool log(const std::string& id, std::string& out);
    void wake() { cv_.notify_all(); }
    // The graphics chip for something other than a model: waits until the ones being made are done,
    // and no new one starts before freeChip. False when giveUp() said so, or the queue stops.
    bool takeChip(const std::function<bool()>& giveUp);
    void freeChip();
    int busy();                                 // models being made now
    std::vector<std::string> engineCommand(const Job& j, const std::string& dir, const Values& now) const;
    std::vector<std::string> finishCommand(const Job& j, const std::string& dir, const Values& now) const;

private:
    typedef std::list<Job> Jobs;
    std::string root() const { return settings_.get("folders.work") + "/jobs"; }
    std::string dirOf(const std::string& id) const { return work_ + "/" + id; }
    void saveJob(const Job& j);
    void load();
    void loop();
    void run(const std::string& id);
    std::vector<Jobs::iterator> line();         // waiting jobs in the order they will be made
    void prune();
    void progress(const std::string& id, double p, const std::string& stage);
    // Seconds with `n` models made at the same time; 0 when nothing like it ran yet.
    double expected(const Values& v, int n) const;
    double per12(const std::string& kind, int n) const;
    void learn(const Job& j, double seconds);
    int running() const;
    static std::string kind(const Values& v);
    Json view(const Job& j, const std::string& owner) const;

    Settings& settings_;
    Library& library_;
    std::string work_;
    std::mutex m_;
    std::condition_variable cv_;
    Jobs jobs_;
    Json times_;
    std::string lastOwner_;
    int guests_;                                // those in or waiting for takeChip
    bool guest_;                                // one of them has the chip
    std::atomic<bool> stopping_;
    std::vector<std::thread> threads_;
};

}  // namespace mk
