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

// side: front back left right, or original: what the person sent, kept to compare with and never given to the engine
struct Picture { std::string side, ext, data; };
std::string originalIn(const std::string& dir);   // that file in a folder, or empty

struct Job {
    std::string id, name, by, owner, state, stage, error, model;  // state: waiting running done failed cancelled
    bool forget;                                // stopped and wanted off the list
    std::string of;                             // only cut this finished model into pieces
    double share;                               // how much of the bar the model takes; the rest is for its pieces
    Values v;
    std::vector<std::pair<std::string, std::string> > pictures;   // side, file name
    long long created, started, finished;
    double progress;
    int together;                               // most models made at the same time during this run
    bool tail;                                  // being finished on the processor: the graphics chip is free for the next
    std::shared_ptr<std::atomic<bool> > cancel; // shared with the thread that makes it
    Job() : forget(false), share(1), created(0), started(0), finished(0), progress(0), together(1), tail(false), cancel(new std::atomic<bool>(false)) {}
};

class Queue {
public:
    Queue(Settings& s, Library& l);
    ~Queue();
    void start();
    void stop();   // running jobs go back to the front of the line
    std::string add(const std::string& name, const std::string& by, const std::string& owner, const Values& v,
                    const std::vector<Picture>& pics, std::string& err, const std::string& of = "");
    // Paints the four views of a model, one colour for each part (small: the arms too), for the cuts to follow. Called with the
    // chip in hand. Returns the fault in words, or empty.
    typedef std::function<std::string(const std::string& sheet, bool small, const std::string& out, const std::string& log,
                                      const std::function<bool()>& halted, const std::function<void(double)>& tell)> Painter;
    void painter(const Painter& p) { painter_ = p; }
    // The main subject of every picture, for the engine; what it writes is picture `i`.cut.png.
    std::vector<std::string> subjectCommand(const Job& j, const std::string& dir, const Values& s) const;
    std::vector<std::string> cutCommand(const Job& j, const std::string& stl, const std::string& map, const std::string& out, const Values& now) const;
    Json list(const std::string& owner);
    Json one(const std::string& id, const std::string& owner);   // with everything it is made with; null when unknown
    // rights: may act on anybody's request
    bool cancel(const std::string& id, const std::string& owner, bool rights, std::string& err, bool forget = false);   // forget: off the list too
    std::string picture(const std::string& id, const std::string& owner, bool rights);   // the front picture of a request not finished yet
    bool toFront(const std::string& id, std::string& err);
    bool log(const std::string& id, std::string& out);
    void wake() { cv_.notify_all(); }
    // The graphics chip for something other than a model: waits until the ones being made are done,
    // and no new one starts before freeChip. False when giveUp() said so, or the queue stops.
    // shared: others that ask so may have it at the same time, as several pictures do.
    bool takeChip(const std::function<bool()>& giveUp, bool shared = false);
    void freeChip();
    // For the page: {jobs, kind, each}. As many models as are made at the same time, and the most one of a kind held on the
    // graphics chip, in bytes: the kind of the server's settings where one was made, else the kind made last; 0 when none was.
    Json plan();
    int busy();
    bool wanted();                              // a model waits for the chip a guest has
    bool idle();                                // nothing being made and nothing about to start
    void clearing(const std::function<void()>& f) { clearing_ = f; }   // called before a model is made: the chip's memory is needed                                 // models being made now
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
    std::string cut(const Job& j, const std::string& model, const std::string& dir, const std::atomic<bool>& halt);   // the fault, or empty
    void prune();
    void progress(const std::string& id, double p, const std::string& stage);
    // Seconds with `n` models made at the same time; 0 when nothing like it ran yet.
    double expected(const Job& j, int n) const;
    double per12(const std::string& kind, int n) const;
    double per12(const std::string& kind, size_t views, int n) const;
    void learn(const Job& j, double seconds, double chip);
    int running() const;
    int chip() const;                           // those of them that use the graphics chip
    static std::string kind(const Values& v);
    Json view(const Job& j, const std::string& owner) const;

    Settings& settings_;
    Library& library_;
    Painter painter_;
    std::function<void()> clearing_;
    std::string work_;
    std::mutex m_;
    std::condition_variable cv_;
    Jobs jobs_;
    Json times_;
    std::string lastOwner_;
    int guests_;                                // those in or waiting for takeChip
    int in_;                                    // how many of them have the chip
    bool alone_;                                // the one that has it does not share it
    std::atomic<bool> stopping_;
    std::vector<std::thread> threads_;
};

}  // namespace mk
