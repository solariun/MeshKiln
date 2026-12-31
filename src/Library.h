// MeshKiln - the finished models folder. Each model is NAME.stl, which people may copy, add or
// remove by hand; what else is known of it lives in .meshkiln/: NAME.glb (the shape, to
// size again), NAME.color.glb and NAME.tex.png (colored copy), NAME.{json,png,src.*}.
// SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "Mesh.h"

namespace mk {

// The settings of one request, as they are kept with its model.
Json printValues(const Values& v);

class Library {
public:
    explicit Library(Settings& s) : settings_(s) {}
    std::string dir() const { return settings_.get("folders.converted"); }
    bool prepare();
    // One page, newest first. filter: all, color, plain, tight.
    Json list(const std::string& query, const std::string& filter, const std::string& sort, size_t page, size_t per);
    Json info(const std::string& id);   // null when there is no such model
    std::string file(const std::string& id, const std::string& kind);  // stl glb thumb source; "" when missing
    // Turns a finished engine file into NAME.stl and its companions; returns the id.
    std::string publish(const std::string& name, const std::string& glb, const std::string& colorGlb, const std::string& texture,
                        const std::string& source, const Values& v, const Json& extra, std::string& err);
    // The pieces made from a model: takes over the files in `from`; `fault` says why there are none.
    bool setParts(const std::string& id, const std::string& from, const std::string& fault, const Values& v, std::string& err);
    // The parts as the picture model marked them, kept with the model until its STL is written again. key: what was asked for.
    std::string map(const std::string& id, const std::string& key, int* tries = NULL);   // the picture made for that, or ""; tries: how often it was painted
    bool setMap(const std::string& id, const std::string& png, const std::string& key, const std::string& list, const std::string& cut);
    std::string mapOf(const std::string& id, int n);   // the n-th painting, while it is kept
    bool useMap(const std::string& id, int n);         // the cut follows that one
    std::string part(const std::string& id, int n);              // the STL of piece n, 0 the pins, -1 all in place; "" when missing
    bool partsZip(const std::string& id, std::string& zip);
    bool resize(const std::string& id, const Values& v, std::string& err);  // same shape, new print settings
    // The same change as a new model, which is as made by itself: its sharpness starts at 0 again. The first one stays.
    std::string copy(const std::string& id, const Values& v, const std::string& title, std::string& err);
    std::string import(const std::string& name, const std::string& data, std::string& err);
    bool rename(const std::string& id, const std::string& title, std::string& err);
    bool remove(const std::string& id, std::string& err);  // to .trash

private:
    // The shape of a model with its print settings changed: v is every value, m the placed shape.
    bool shape(const std::string& id, const Json& j, const Values& changes, Values& v, Mesh& m, std::string& err);
    Json picture(const std::string& id, const Mesh& m, const Values& v);
    std::string meta(const std::string& id, const std::string& ext) const { return dir() + "/.meshkiln/" + id + ext; }
    bool has(const std::string& id) const;
    std::string freeName(const std::string& title) const;
    Settings& settings_;
    std::mutex m_;       // guards the files
    std::mutex cacheM_;
    std::map<std::string, std::pair<long long, Json> > cache_;
};

}  // namespace mk
