// MeshKiln - pictures from words, and new ones from other pictures and words. One at a time,
// between the 3D models: both need the whole graphics chip. SPDX-License-Identifier: MIT
#pragma once
#include "Keeper.h"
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
                    const std::vector<Picture>& from, std::string& err, bool statue = false, const std::string& name = "",
                    const std::string& sides = "", int cols = 0, const std::string& turn = "off", bool base = false, bool color = false);
    // turn: "back" or "all", the other sides that are drawn from the one picture. base: with a flat round base under it.
    // color: the statue is painted in the colors of the picture instead of grey, so that a colored copy can be made from it.
    // A statue of several views: the picture is a sheet of equal cells, read like a page, `cols` in a row. sides: "front,right,back,left".
    // The finished sheet cut along its cells, each called by its side; empty when the statue has one view.
    std::vector<Picture> views(const std::string& id, const std::string& owner, std::string& err) const;
    // The same picture to start from, drawn anew; `prompt` is then what to change. The first one is no longer waited for.
    std::string again(const std::string& id, const std::string& owner, const std::string& prompt, std::string& err);
    std::string start(const std::string& id, const std::string& owner) const;    // the picture it started from, for its owner only
    std::string statue(const std::string& id, const std::string& owner, std::string& name) const;   // a finished one of theirs: its PNG, or empty
    void approved(const std::string& id);
    void how(const std::string& id, std::string& turn, bool& base, bool& color) const;   // what was asked for a statue
    static std::string statueWords(const std::string& more, const std::string& sides = "", int cols = 0, bool base = false, bool color = false);   // what is asked for a statue of the picture, grey or painted
    static std::string turnWords(const std::string& side, const std::string& more, bool base, bool color = false);   // and for another side of it: right, back or left
    // {now, model, state: {...}, models: [...], items: [...]}; the items are those of `owner` only.
    Json list(const std::string& owner);
    Json line(const std::string& owner);   // everybody's pictures being drawn or waiting, in order; name and id for the owner only
    bool remove(const std::string& id, const std::string& owner, std::string& err, bool forget = false);   // stops a running one, which stays on the list unless forgotten
    std::string file(const std::string& id) const;                                     // the PNG, or empty
    // Turns another model on, then loads it and draws a small test, told step by step in state.
    bool use(const std::string& model, const std::string& precision, std::string& err);   // precision: standard, full, or empty for as it is
    // One flat colour for each part of a grey model seen from four sides. The caller has the chip. list: the pieces
    // a person asked for (Params.h), or empty for those of a model kit; try: 0, and one more for each time it is painted again.
    std::string colorParts(const std::string& sheet, bool small, const std::string& list, int again, const std::string& out, const std::string& log,
                           const std::function<bool()>& halted, const std::function<void(double)>& tell) const;
    static std::string partsWords(const std::string& list, bool small);   // what the picture model is asked for that
    std::vector<std::string> command(const std::string& model, const std::string& prompt, int w, int h, int steps, long long seed,
                                     const std::vector<std::string>& from, const std::string& out) const;

    void clear(bool all = false);   // out of the chip's memory, for a 3D model: the further copies always, the first unless there is room for both
    // The program that stays, and what it is asked for. copy: which of the copies that draw at the same time.
    std::vector<std::string> serverCommand(const std::string& model, int copy = 0) const;
    enum { kCopies = 4 };   // the most pictures at the same time, each with the model in memory once more
    int together() const;   // how many are drawn at the same time now: the setting, or fewer when no more fit
    // For the page: {copies, each, kept}. As many as are drawn at the same time, what one holds on the graphics chip while it
    // draws, and what stays there while 3D models are made (the model's files, with "Keep it in memory" and "Stay beside 3D models").
    Json plan() const;
    // For the page to work out what fits: {chip, painters: {id: {standard: {files, each}, full, measured}}, painter, precision, copies, beside}.
    // `chip` is what the graphics chip may use, in bytes, 0 where the system does not say; `files` what a picture model holds
    // there, `each` what it holds while it draws.
    Json room() const;
    int fit() const;        // how many copies of the model the graphics chip's memory holds while they draw; 0 when the system does not say
    static Json request(const std::string& model, const std::string& prompt, int w, int h, int steps, long long seed, const std::vector<std::string>& from);

private:
    struct Item {
        std::string id, name, prompt, owner, model, shape, sides, state, stage, error;   // state: waiting running done failed cancelled
        std::vector<std::string> from;
        int cols, fell;   // fell: how often the server died while drawing it
        long long seed, created, started, finished;
        double progress;
        bool cancel, forget, statue, used, turn, base, color;   // used: its 3D model was asked for, or another one was drawn instead
        bool taken;   // one of the hands has it, though it may still wait for the chip
        Item() : cols(0), fell(0), seed(0), created(0), started(0), finished(0), progress(0), cancel(false), forget(false), statue(false), used(false), turn(false), base(false), color(false), taken(false) {}
    };
    typedef std::list<Item> Items;
    void load();
    void save(const Item& i) const;
    void loop(int copy);
    void paint(Item i, int copy);
    bool mayDraw(int copy) const;   // with m_ held
    // Draws, with the model kept in memory if that is wanted and possible. The caller has the chip.
    std::string make(const std::string& model, const std::string& prompt, int w, int h, int steps, long long seed, const std::vector<std::string>& from,
                     const std::string& out, const std::string& log, const std::function<bool()>& halted, const std::function<void(int, double)>& tell, int copy = 0) const;
    std::string kept(int copy, const char* ending) const { return work_ + "/painter" + (copy ? "-" + std::to_string(copy + 1) : std::string()) + ending; }
    bool keeps(const std::string& model) const;
    void warm();   // loads the model again while nothing else wants the chip
    void test(const std::string& model);
    std::string run(const std::vector<std::string>& argv, const std::string& log, const std::function<bool()>& halted,
                    const std::function<void(int, double)>& tell) const;   // the fault in words, or empty
    void prune();
    double takes(const Item& i) const;
    static std::string turned(const Item& i) { return !i.turn ? "off" : i.sides == "front,back" ? "back" : "all"; }
    double takes(const std::string& model, bool sheet, int turned) const;   // seconds, 0 when unknown
    std::string dirOf(const std::string& id) const { return work_ + "/" + id; }

    Settings& settings_;
    Queue& queue_;
    std::string work_;
    mutable Keeper keepers_[kCopies];
    mutable std::mutex unfit_;
    mutable std::string cannot_;   // the model that could not be kept; it is loaded for each picture instead
    mutable int room_;             // how many copies fit, learned when one fell beside the others
    mutable std::string roomFor_;  // the model, precision and setting that was learned with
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
    std::thread threads_[kCopies];   // one hand for each copy; those beyond the setting rest
    bool busy_[kCopies];             // with m_
    std::string drawing_[kCopies];   // the model each hand draws with
};

// True where `side`, asked for as another side of the sculpture in `front`, shows the front once more.
bool sameView(const std::string& front, const std::string& side);
// How many of the 96 points along one edge of the picture a statue covers, on the edge where that is most: 0 for one that is whole.
int edgePoints(const std::string& file);

}  // namespace mk
