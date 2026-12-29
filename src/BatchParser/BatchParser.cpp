#include "BatchParser.h"
#include <algorithm>
#include <exception>
#include <mutex>
#include <thread>
#include <utility>

namespace gerber
{
namespace
{
void readFile(const BatchInput &input, BatchResult &result)
{
    try
    {
        if (const auto *options = std::get_if<ParseOptions>(&input.options))
            result.document.emplace<GerberDocument>(GerberDocument::read(input.path, *options));
        else
            result.document.emplace<DrillDocument>(
                ExcellonParser::read(input.path, std::get<DrillParseOptions>(input.options)));
        result.status = BatchStatus::Success;
    }
    catch (const std::exception &e)
    {
        result.error = e.what();
        result.status = BatchStatus::Failed;
    }
    catch (...)
    {
        result.error = "Unknown parser exception";
        result.status = BatchStatus::Failed;
    }
}
} // namespace

std::vector<BatchResult> BatchParser::read(const std::vector<BatchInput> &files, BatchOptions options)
{
    std::vector<BatchResult> results(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) results[i].path = files[i].path;
    if (files.empty() || (options.cancel && options.cancel->load())) return results;

    const auto automatic = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    const auto count = std::min(files.size(), options.maxWorkers ? options.maxWorkers : automatic);
    std::size_t next = 0, completed = 0;
    std::exception_ptr callbackError;
    std::mutex state;
    auto worker = [&] {
        for (;;)
        {
            std::size_t index;
            {
                std::lock_guard<std::mutex> guard(state);
                if (next == files.size() || callbackError || (options.cancel && options.cancel->load())) return;
                index = next++;
            }
            // Each worker owns a different preallocated slot. No lock during parsing or composition.
            readFile(files[index], results[index]);
            if (!options.progress) continue;
            std::lock_guard<std::mutex> guard(state);
            if (callbackError) return;
            try
            {
                options.progress(++completed, files.size());
            }
            catch (...)
            {
                callbackError = std::current_exception();
                return;
            }
        }
    };

    // The caller is one worker. Futures also join during unwinding if launching a worker fails.
    std::vector<std::future<void>> workers;
    workers.reserve(count - 1);
    for (std::size_t i = 1; i < count; ++i) workers.emplace_back(std::async(std::launch::async, worker));
    worker();
    for (auto &task : workers) task.get();
    if (callbackError) std::rethrow_exception(callbackError);
    return results;
}

std::future<std::vector<BatchResult>> BatchParser::readAsync(std::vector<BatchInput> files, BatchOptions options)
{
    return std::async(std::launch::async, [inputs = std::move(files), opts = std::move(options)]() mutable {
        return read(inputs, std::move(opts));
    });
}
} // namespace gerber
