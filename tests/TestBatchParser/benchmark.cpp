#include "BatchParser.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

using Clock = std::chrono::steady_clock;

int main()
try
{
    using namespace gerber;
    ParseOptions deferred;
    deferred.autoCompose = false;
    std::vector<BatchInput> files;
    std::vector<GerberDocument::Paths> reference;
    const auto start = Clock::now();
    for (auto name : {"2301113987-c-gtl", "2301115633-lg-gtl", "P20230731.gtl"})
    {
        auto path = std::filesystem::path(FIXTURES) / name;
        files.push_back({path});
        const auto a = Clock::now();
        auto doc = GerberDocument::read(path, deferred);
        const auto b = Clock::now();
        doc.compose();
        const auto c = Clock::now();
        std::cout << name << " read_s=" << std::chrono::duration<double>(b-a).count()
                  << " compose_s=" << std::chrono::duration<double>(c-b).count()
                  << " contours=" << doc.copper.size() << '\n';
        reference.push_back(std::move(doc.copper));
    }
    const auto serial = std::chrono::duration<double>(Clock::now()-start).count();
    BatchOptions options;
    options.maxWorkers = 3;
    const auto begin = Clock::now();
    auto results = BatchParser::read(files, options);
    const auto parallel = std::chrono::duration<double>(Clock::now()-begin).count();
    for (size_t i = 0; i < files.size(); ++i)
    {
        const auto &result = results.at(i);
        if (result.status != BatchStatus::Success) throw std::runtime_error(result.error);
        if (std::get<GerberDocument>(result.document).copper != reference[i])
            throw std::runtime_error("Batch/serial geometry mismatch");
    }
    std::cout << "serial_s=" << serial << " batch_s=" << parallel << " identical_paths=yes\n";
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
