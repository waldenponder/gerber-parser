#include "BatchParser.h"
#include <iostream>
#include <stdexcept>

namespace
{
using namespace gerber;
using Path = std::filesystem::path;

const Path board = Path(FIXTURES) / "2301115633lg.dat";
const Path holes = Path(DRILL_FIXTURES) / "blind-vias.drl";

void check(bool condition, const char *message)
{
    if (!condition) throw std::logic_error(message);
}

void mixedBatch()
{
    ParseOptions deferred;
    deferred.autoCompose = false;
    DrillParseOptions deferredDrill;
    deferredDrill.autoCompose = false;
    const std::vector<BatchInput> files{
        {board},
        {board.parent_path() / "missing-test-file.gbr"},
        {holes, DrillParseOptions{}},
        {board, deferred},
        {holes, deferredDrill},
        {board, DrillParseOptions{}}, // wrong reader must fail, even for .dat
        {Path(FIXTURES) / "blend2d_unit_inches.gbr"},
    };
    BatchOptions opts;
    opts.maxWorkers = 3;
    std::size_t reports = 0;
    opts.progress = [&](std::size_t done, std::size_t total) {
        check(done == ++reports && total == files.size(), "progress order");
    };
    auto results = BatchParser::readAsync(files, opts).get();
    check(reports == files.size() && results.size() == files.size(), "one report per completion");
    for (std::size_t i = 0; i < files.size(); ++i)
    {
        const auto &result = results[i];
        check(result.path == files[i].path, "input order");
        if (i == 1 || i == 5)
        {
            check(result.status == BatchStatus::Failed && !result.error.empty() &&
                  std::holds_alternative<std::monostate>(result.document), "isolated read or parse error");
            continue;
        }
        check(result.status == BatchStatus::Success && result.error.empty(), "successful sibling file");
        if (i == 2 || i == 4)
        {
            auto &d = std::get<DrillDocument>(results[i].document);
            check(d.composed == (i == 2) && d.cuts.size() == 4, "drill options");
            if (!d.composed) d.compose();
            check(d.removed == ExcellonParser::read(holes).removed, "drill geometry vs serial");
        }
        else
        {
            auto &d = std::get<GerberDocument>(results[i].document);
            check(d.composed == (i != 3) && d.inches == (i == 6), "independent Gerber options and units");
            if (!d.composed) d.compose();
            check(d.copper == GerberDocument::read(files[i].path).copper, "Gerber geometry vs serial");
        }
    }
}

void cancellation()
{
    std::vector<BatchInput> files(24, BatchInput{board});
    BatchOptions opts;
    opts.maxWorkers = 3;
    opts.cancel = std::make_shared<std::atomic_bool>(false);
    std::size_t completed = 0;
    opts.progress = [&](std::size_t n, std::size_t) {
        completed = n;
        if (n == 1) opts.cancel->store(true);
    };
    auto results = BatchParser::read(files, opts);
    // At the first callback, no worker has started a second file.
    check(completed >= 1 && completed <= opts.maxWorkers, "bounded number of in-flight files");
    for (std::size_t i = 0; i < results.size(); ++i)
        check(results[i].status == (i < completed ? BatchStatus::Success : BatchStatus::Cancelled),
              "finish in-flight files, cancel unstarted ones");

    completed = 0;
    auto stopped = BatchParser::readAsync(files, opts).get();
    check(stopped.size() == files.size() && completed == 0, "pre-cancelled batch");
    for (const auto &r : stopped)
        check(r.path == board && r.status == BatchStatus::Cancelled && r.error.empty(), "cancelled slot");
}

void callbackFailure()
{
    std::size_t calls = 0;
    BatchOptions opts;
    opts.maxWorkers = 2;
    opts.progress = [&](std::size_t, std::size_t) {
        ++calls;
        throw std::runtime_error("callback failure");
    };
    check(BatchParser::read({}, opts).empty() && !calls, "empty batch");
    auto task = BatchParser::readAsync(std::vector<BatchInput>(12, BatchInput{board}), opts);
    try { task.get(); }
    catch (const std::runtime_error &e)
    {
        check(std::string(e.what()) == "callback failure" && calls == 1, "propagate callback error once");
        return;
    }
    throw std::logic_error("callback exception lost");
}
} // namespace

int main()
try
{
    mixedBatch();
    cancellation();
    callbackFailure();
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
