// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Destiny.exe - the in-game report worker (see ingame_report_win.h). Each session has its own Ctx, shared by the UI thread and its worker;
// the worker holds a reference, so nothing it touches is destroyed under it.
#include "ingame_report_win.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "d1l/file_guard.h"
#include "d1l/ingame_report.h"
#include "event_log.h"
#include "win_util.h"

namespace d1_ingame {
namespace {

namespace fs = std::filesystem;
using d1lw::widen;

struct Ctx {
    Paths paths;
    unsigned id = 0;
    std::atomic<bool> stop{false};
    std::mutex lock;
    std::condition_variable cv;
    bool done = false;  // the worker has returned
    bool ready = false;
    d1_upload::Inputs inputs;
    d1l::SessionFacts facts;
    std::thread worker;
    // the worker's own: how many reports this session took, and when the last one was
    int accepted = 0;
    std::int64_t lastAcceptedMs = 0;
};

struct Registry {
    std::mutex lock;
    std::shared_ptr<Ctx> current;
    std::vector<std::shared_ptr<Ctx>> retired;  // stopped, maybe still sending
    unsigned next = 0;
};
Registry& registry() {
    static Registry* r = new Registry;  // never destroyed: a worker may outlive main's statics
    return *r;
}

std::int64_t steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void removeFiles(const Paths& p) {
    std::error_code ec;
    for (const std::wstring* f : {&p.request, &p.result}) {
        if (f->empty()) continue;
        fs::remove(fs::path(*f), ec);
        fs::remove(fs::path(*f + L".tmp"), ec);
    }
    if (!p.request.empty()) d1l::removeTakenFiles(fs::path(p.request));
}

void writeResult(Ctx& c, std::int64_t ms, bool ok, const std::string& id, const std::string& message) {
    if (c.stop.load()) return;  // the session ended: nothing is left behind
    d1l::writeDurable(fs::path(c.paths.result), d1l::inGameResultJson(ms, ok, id, message));
    if (c.stop.load()) {  // it ended meanwhile
        std::error_code ec;
        fs::remove(fs::path(c.paths.result), ec);
    }
    d1_events::write(std::wstring(L"in-game report result written: ") + (ok ? L"sent " + widen(id) : L"not sent: " + widen(message)));
}

// One request: taken by rename (so the emulator's next write cannot meet a half-done read), parsed, gated, sent.
void handle(Ctx& c) {
    std::string text;
    const d1l::TakeResult took = d1l::takeRequestFile(fs::path(c.paths.request), "r" + std::to_string(c.id), text);
    if (took == d1l::TakeResult::None) return;
    d1l::InGameRequest req;
    std::string error;
    if (took != d1l::TakeResult::Taken || !d1l::parseInGameRequest(text, req, error)) {
        d1_events::write(L"in-game report request refused: " + widen(took == d1l::TakeResult::Taken ? error : std::string("unreadable")));
        writeResult(c, req.requestedUnixMs, false, {}, "the request could not be read");  // requested_unix_ms is 0 when it could not be read
        return;
    }
    d1_events::write(L"in-game report requested (" + std::wstring(req.screenshotRequested ? L"with" : L"without") + L" screenshot, " +
                     (req.hasPosition ? L"with" : L"without") + L" position): sending as the Report a problem button does, the in-game press is the confirmation");
    const d1l::InGameGate gate = d1l::inGameGate(c.accepted, c.lastAcceptedMs, steadyMs());
    if (gate != d1l::InGameGate::Ok) {
        d1_events::write(L"in-game report refused: " + widen(d1l::inGameGateMessage(gate)));
        writeResult(c, req.requestedUnixMs, false, {}, d1l::inGameGateMessage(gate));
        return;
    }
    ++c.accepted;
    c.lastAcceptedMs = steadyMs();
    std::string png;
    if (req.screenshotRequested && !c.paths.screenshots.empty()) {
        if (!d1l::waitForScreenshot(fs::path(c.paths.screenshots), req.requestedUnixMs, d1l::kInGameScreenshotWaitMs, png)) {
            png.clear();
            d1_events::write(L"in-game report: no screenshot written in time (or too large); sent without");
        }
    }
    d1_upload::Inputs in;
    d1l::SessionFacts f;
    {
        std::lock_guard<std::mutex> g(c.lock);
        in = c.inputs;
        f = c.facts;
    }
    const d1_upload::InGameOutcome out = d1_upload::submitInGame(in, f, d1l::inGameDescription(req), png);
    writeResult(c, req.requestedUnixMs, out.ok, out.id, out.message);
}

void run(std::shared_ptr<Ctx> c) {
    while (!c->stop.load()) {
        bool ready = false;
        {
            std::lock_guard<std::mutex> g(c->lock);
            ready = c->ready;
        }
        std::error_code ec;
        // Not ready: the request stays where it is and is looked at again next second.
        if (ready && !c->stop.load() && fs::exists(fs::path(c->paths.request), ec)) handle(*c);
        std::unique_lock<std::mutex> g(c->lock);
        c->cv.wait_for(g, std::chrono::seconds(1), [&] { return c->stop.load(); });
    }
    std::lock_guard<std::mutex> g(c->lock);
    c->done = true;
    c->cv.notify_all();
}

void stopCtx(const std::shared_ptr<Ctx>& c) {
    {
        std::lock_guard<std::mutex> g(c->lock);
        c->stop = true;
    }
    c->cv.notify_all();
}

// Joins the workers that have finished; the rest stay in `retired`.
void reap(Registry& r) {
    std::vector<std::shared_ptr<Ctx>> keep;
    for (auto& c : r.retired) {
        bool done;
        {
            std::lock_guard<std::mutex> g(c->lock);
            done = c->done;
        }
        if (done) {
            if (c->worker.joinable()) c->worker.join();
        } else {
            keep.push_back(c);
        }
    }
    r.retired = std::move(keep);
}

}  // namespace

void begin(const Paths& paths) {
    Registry& r = registry();
    std::lock_guard<std::mutex> g(r.lock);
    if (r.current) {
        stopCtx(r.current);
        r.retired.push_back(std::move(r.current));
        r.current.reset();
    }
    reap(r);
    if (paths.request.empty() || paths.result.empty()) return;
    removeFiles(paths);
    auto c = std::make_shared<Ctx>();
    c->paths = paths;
    c->id = ++r.next;
    c->worker = std::thread(run, c);
    r.current = c;
}

void publish(const d1_upload::Inputs& in, const d1l::SessionFacts& facts) {
    std::shared_ptr<Ctx> c;
    {
        Registry& r = registry();
        std::lock_guard<std::mutex> g(r.lock);
        c = r.current;
    }
    if (!c) return;
    std::lock_guard<std::mutex> g(c->lock);
    c->inputs = in;
    c->facts = facts;
    c->ready = true;
}

void end() {
    Registry& r = registry();
    Paths p;
    {
        std::lock_guard<std::mutex> g(r.lock);
        if (!r.current) return;
        p = r.current->paths;
        stopCtx(r.current);
        r.retired.push_back(std::move(r.current));
        r.current.reset();
        reap(r);
    }
    removeFiles(p);
}

bool shutdown(int maxWaitMs) {
    Registry& r = registry();
    std::vector<std::shared_ptr<Ctx>> all;
    {
        std::lock_guard<std::mutex> g(r.lock);
        if (r.current) {
            stopCtx(r.current);
            r.retired.push_back(std::move(r.current));
            r.current.reset();
        }
        all = r.retired;
        r.retired.clear();
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(maxWaitMs);
    bool stillSending = false;
    for (auto& c : all) {
        std::unique_lock<std::mutex> g(c->lock);
        const bool done = c->cv.wait_until(g, deadline, [&] { return c->done; });
        g.unlock();
        if (done && c->worker.joinable()) c->worker.join();
        else if (c->worker.joinable()) {
            c->worker.detach();  // still sending: its Ctx lives as long as it does
            stillSending = true;
        }
    }
    return stillSending;
}

}  // namespace d1_ingame
