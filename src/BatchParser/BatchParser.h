#pragma once

#include "ExcellonParser.h"
#include "GerberDocument.h"
#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <variant>

namespace gerber
{
struct BatchInput
{
    std::filesystem::path path;
    // Choose the reader explicitly. A .dat or .rout file can also contain Gerber.
    std::variant<ParseOptions, DrillParseOptions> options = ParseOptions{};
};

enum class BatchStatus { Success, Failed, Cancelled };

struct BatchResult
{
    std::filesystem::path path;
    BatchStatus status = BatchStatus::Cancelled;
    std::variant<std::monostate, GerberDocument, DrillDocument> document;
    std::string error;
};

struct BatchOptions
{
    std::size_t maxWorkers = 0; // zero selects up to eight hardware threads
    // Serialized on worker threads, once per finished file (including errors).
    // A callback exception stops new work and reaches the caller after joining.
    std::function<void(std::size_t completed, std::size_t total)> progress;
    // Set to true to stop scheduling. Already started files finish normally.
    std::shared_ptr<std::atomic_bool> cancel;
};

struct BatchParser
{
    // One result per input in input order, including failures and unstarted files.
    static std::vector<BatchResult> read(const std::vector<BatchInput> &files, BatchOptions options = {});
    // The task owns the input list and options. Keep callback captures alive until get().
    static std::future<std::vector<BatchResult>> readAsync(std::vector<BatchInput> files,
                                                           BatchOptions options = {});
};
} // namespace gerber
