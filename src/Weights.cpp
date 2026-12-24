// SPDX-License-Identifier: MIT
#include "Weights.h"

#include <sys/stat.h>

#include "Util.h"

namespace mk {

namespace {
const char kSource[] = "https://huggingface.co/ilintar/trellis2-gguf";

struct Type { const char *id, *folder, *label, *says; };
const Type kTypes[] = {
    {"q4", "q4/", "Small (q4)", "Most networks stored in about 4 bits per number. The smallest download, the least memory and slightly the fastest; it looked as good as q8 in our comparison of one picture. What the Linux installer turns on."},
    {"q8", "q8/", "Balanced (q8)", "About 8 bits per number, usually very close to the original. What MeshKiln downloads by itself, and what it was tested with: up to 5.6 GB of memory at Detail 512 on a Mac."},
    {"f16", "", "Full (f16)", "16 bits per number, the precision the engine calculates in. The largest download and the most memory. For graphics cards with plenty of room."},
};
// Sizes in bytes as published on 2026-12-24. They also tell which type a file on disk is.
struct File { const char *name, *does, *need; double q4, q8, f16; };
const File kFiles[] = {
    {"dinov3", "Looks at the picture and describes it to the other networks.", "always", 172662976, 323657920, 606773440},
    {"ss_flow", "Works out the rough form in 3D.", "always", 730496672, 1376059040, 2586488480},
    {"ss_dec", "Turns that rough form into blocks of space.", "always", 147379392, 147379392, 147379392},
    {"shape_flow_512", "Works out the detail of the shape.", "always", 730520576, 1376125952, 2586636032},
    {"shape_dec", "Turns the detail into a surface.", "always", 845423552, 881361568, 948745344},
    {"shape_flow_1024", "Finer detail.", "Detail 1024 and 1536", 730520576, 1376125952, 2586636032},
    {"birefnet", "Cuts the subject out of its background.", "neural cut-out", 882749024, 882749024, 882749024},
    {"tex_flow_512", "Works out the colors.", "color", 730548224, 1376178176, 2586734336},
    {"tex_flow_1024", "Finer colors.", "color above 512", 730548224, 1376178176, 2586734336},
    {"tex_dec", "Turns the colors into an image.", "color", 845414272, 881344576, 948713888},
};
const size_t kTypeCount = sizeof kTypes / sizeof kTypes[0], kFileCount = sizeof kFiles / sizeof kFiles[0];
double sizeOf(const File& f, size_t type) { return type == 0 ? f.q4 : type == 1 ? f.q8 : f.f16; }
}  // namespace

Json weights(const Values& v) {
    const std::string folder = text(v, "engine.models");
    Json out = Json::object(), types = Json::array(), files = Json::array();
    double total[kTypeCount] = {0, 0, 0};
    std::string installed;
    for (size_t i = 0; i < kFileCount; ++i) {
        const File& f = kFiles[i];
        Json o = Json::object(), sizes = Json::object(), links = Json::object();
        struct stat st;
        const bool there = stat((folder + "/" + f.name + ".gguf").c_str(), &st) == 0 && S_ISREG(st.st_mode);
        const bool alike = f.q4 == f.q8 && f.q8 == f.f16;
        std::string have = there ? "other" : "";   // present, of a size not published
        for (size_t t = 0; t < kTypeCount; ++t) {
            total[t] += sizeOf(f, t);
            sizes.set(kTypes[t].id, sizeOf(f, t));
            links.set(kTypes[t].id, std::string(kSource) + "/resolve/main/" + kTypes[t].folder + f.name + ".gguf?download=true");
            if (there && (double)st.st_size == sizeOf(f, t)) have = alike ? "same" : kTypes[t].id;
        }
        if (there && have != "same") installed = installed.empty() || installed == have ? have : "mixed";
        files.push(o.set("name", std::string(f.name) + ".gguf").set("does", f.does).set("need", f.need).set("have", have).set("sizes", sizes).set("links", links));
    }
    for (size_t t = 0; t < kTypeCount; ++t) {
        const std::string id = kTypes[t].id, sub = std::string(kTypes[t].folder);
        Json o = Json::object();
        // Each type in its own folder, so that trying another one replaces nothing.
        o.set("id", id).set("label", kTypes[t].label).set("says", kTypes[t].says).set("bytes", total[t]).set("folder", "models-" + id);
        o.set("page", std::string(kSource) + "/tree/main" + (sub.empty() ? "" : "/" + id)).set("command", "sh tools/get-models.sh " + id + " models-" + id);
        types.push(o);
    }
    return out.set("source", kSource).set("model", "https://huggingface.co/microsoft/TRELLIS.2-4B").set("engine", "https://github.com/pwilkin/trellis.cpp")
        .set("folder", folder).set("installed", installed).set("types", types).set("files", files);
}

}  // namespace mk
