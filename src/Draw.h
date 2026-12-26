// MeshKiln - pictures from words, and new ones from other pictures and words. One at a time,
// between the 3D models: both need the whole graphics chip. SPDX-License-Identifier: MIT
#pragma once
#include "Queue.h"

namespace mk {

class Draw {
public:
    Draw(Settings& s, Queue& q);
    ~Draw();
    void start();
    void stop();   // a running picture goes back to the front of the line
    // `from`: pictures to start from, 0 to 4. shape: portrait, square or landscape.
    std::string add(const std::string& prompt, const std::string& owner, const std::string& shape, long long seed,
                    const std::vector<Picture>& from, std::string& err);
    // {now, model, state: {...}, models: [...], items: [...]}; the items are those of `owner` only.
    Json list(const std::string& owner);
    bool remove(const std::string& id, const std::string& owner, std::string& err);   // also stops it
    std::string file(const std::string& id) const;                                     // the PNG, or empty
    // Turns another model on, then loads it and draws a small test, told step by step in state.
    bool use(const std::string& model, std::string& err);
    std::vector<std::string> command(const std::string& model, const std::string& prompt, int w, int h, int steps, long long seed,
                                     const std::vector<std::string>& from, const std::string& out) const;

private:
    struct Item {
        std::string id, prompt, owner, model, shape, state, stage, error;   // state: waiting running done failed cancelled
        std::vector<std::string> from;
        long long seed, created, started, finished;
        double progress;
        bool cancel;
        Item() : seed(0), created(0), started(0), finished(0), progress(0), cancel(false) {}
    };
    typedef std::list<Item> Items;
    void load();
    void save(const Item& i) const;
    void loop();
    void paint(Item i);
    void test(const std::string& model);
    std::string run(const std::vector<std::string>& argv, const std::string& log, const std::function<bool()>& halted,
                    const std::function<void(int, double)>& tell) const;   // the fault in words, or empty
    void prune();
    std::string dirOf(const std::string& id) const { return work_ + "/" + id; }

    Settings& settings_;
    Queue& queue_;
    std::string work_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    Items items_;
    Json times_;
    // The last change of model, as the page shows it.
    std::string wanted_, tested_, fault_;
    int step_;            // 0 none, 1 waiting for the chip, 2 text reader, 3 painter, 4 drawing the test, 5 online, 6 failed
    double progress_;
    long long since_, ended_;
    std::atomic<bool> stopping_;
    std::thread thread_;
};

}  // namespace mk
