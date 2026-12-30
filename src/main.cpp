// MeshKiln - pictures to printable STL, on your own machine. SPDX-License-Identifier: MIT
#include <csignal>
#include <cstdio>
#include <cstring>

#include "Convert.h"
#include "Util.h"
#include "Web.h"

static inix::HttpServer* server = NULL;
static void onSignal(int) { if (server) server->stop(); }

int main(int argc, char** argv) {
    std::string ini = "meshkiln.ini";
    bool check = false;
    mk::Values set;
    std::string get;
    for (int i = 1; i < argc; ++i) {
        if ((!std::strcmp(argv[i], "-c") || !std::strcmp(argv[i], "--config")) && i + 1 < argc) ini = argv[++i];
        else if (!std::strcmp(argv[i], "--check")) check = true;
        else if (!std::strcmp(argv[i], "--get") && i + 1 < argc) get = argv[++i];
        else if (!std::strcmp(argv[i], "--set") && i + 1 < argc && std::strchr(argv[i + 1], '=')) {
            const std::string s = argv[++i];
            set[s.substr(0, s.find('='))] = s.substr(s.find('=') + 1);
        }
        else if (!std::strcmp(argv[i], "--weights") && i + 5 < argc) {   // for tools/get-models.sh
            std::string said, err;
            if (!mk::convertWeights(argv[i + 1], argv[i + 2], argv[i + 3], argv[i + 4], argv[i + 5], said, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            std::printf("%s\n", said.c_str());
            return 0;
        }
        else if (!std::strcmp(argv[i], "--version")) { std::printf("meshkiln %s\n", MESHKILN_VERSION); return 0; }
        else {
            std::fprintf(stderr, "usage: meshkiln [-c FILE.ini] [--check] [--get KEY] [--set KEY=VALUE]... [--version]\n"
                                 "       meshkiln --weights FROM.safetensors SETTINGS.json KIND NAME TO.gguf\n"
                                 "  -c FILE   settings (meshkiln.ini here; made with explained defaults if missing)\n"
                                 "  --check   report problems in the settings and the engine, then stop\n"
                                 "  --get     print one setting, such as engine.models\n"
                                 "  --set     change settings in the file, all of them or none, then stop\n"
                                 "  --weights writes a network published as safetensors as the engine reads it\n");
            return 2;
        }
    }
    const std::vector<std::string> wrong = mk::schema().selfCheck();
    for (size_t i = 0; i < wrong.size(); ++i) std::fprintf(stderr, "schema: %s\n", wrong[i].c_str());
    if (!wrong.empty()) return 1;

    mk::Settings settings(mk::schema(), ini);
    std::vector<inix::Problem> p;
    if (!settings.load(p)) { std::fprintf(stderr, "Cannot read or create %s\n", ini.c_str()); return 1; }
    for (size_t i = 0; i < p.size(); ++i) std::fprintf(stderr, "%s:%d: %s\n", ini.c_str(), p[i].line, p[i].message.c_str());
    if (!get.empty()) {
        const inix::Param* q = mk::schema().find(get);
        if (!q || q->type() == inix::Secret) { std::fprintf(stderr, "There is no setting called %s to show.\n", get.c_str()); return 1; }
        std::printf("%s\n", settings.get(get).c_str());
        return 0;
    }
    if (!set.empty()) {
        p.clear();
        const bool ok = settings.change(set, p);
        for (size_t i = 0; i < p.size(); ++i) std::fprintf(stderr, "%s: %s\n", p[i].key.c_str(), p[i].message.c_str());
        return ok ? 0 : 1;
    }
    const std::vector<std::string> faults = mk::engineFaults(settings.all());
    for (size_t i = 0; i < faults.size(); ++i) std::fprintf(stderr, "%s\n", faults[i].c_str());
    if (check) { if (p.empty() && faults.empty()) std::printf("All is well.\n"); return p.empty() && faults.empty() ? 0 : 1; }

    mk::Library library(settings);
    if (!library.prepare()) { std::fprintf(stderr, "Cannot write to the folder %s\n", library.dir().c_str()); return 1; }
    mk::Queue queue(settings, library);
    mk::Draw draw(settings, queue);
    queue.painter([&](const std::string& sheet, bool small, const std::string& list, int again, const std::string& out, const std::string& log, const std::function<bool()>& halted, const std::function<void(double)>& tell) {
        return draw.colorParts(sheet, small, list, again, out, log, halted, tell);
    });
    queue.clearing([&](bool all) { draw.clear(all); });
    queue.beside([&]() { return draw.plan().get("kept").asNumber(); });
    mk::Web web(settings, queue, library, draw);
    settings.onChange([&](const std::vector<std::string>&) { library.prepare(); queue.wake(); });

    inix::HttpServer http([&](const inix::Request& r) { return web.answer(r); });
    http.bodyLimit([&](const inix::Request& r) { return mk::Web::bodyLimit(settings, r); });
    http.allowHosts([&]() { return settings.list("access.hosts"); });
    std::string error;
    const std::string host = settings.get("server.host");
    if (!http.listen(host, (int)settings.integer("server.port"), error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    server = &http;
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    draw.start();
    queue.start();   // after the port is ours: two servers must not share one queue
    std::printf("MeshKiln %s at http://%s:%d/\n", MESHKILN_VERSION, host == "0.0.0.0" || host == "::" ? "localhost" : host.c_str(), http.port());
    std::fflush(stdout);
    http.run();
    std::printf("Stopping. An unfinished model starts again next time.\n");
    draw.stop();
    queue.stop();
    return 0;
}
