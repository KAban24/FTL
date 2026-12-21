#include "BenchHarness.hpp"

#include <inttypes.h>

namespace ftlbench {
namespace {

struct TailAccum {
    double p50 = 0.0;
    double p99 = 0.0;
    double p999 = 0.0;
    double max = 0.0;
};

struct VariantData {
    std::vector<double> samples;
    std::vector<double> tailP50;
    std::vector<double> tailP99;
    std::vector<double> tailP999;
    std::vector<double> tailMax;
    std::uint64_t checksum = 0;
    std::uint64_t ops = 0;
    std::uint64_t tailCount = 0;
};

struct CaseReport {
    std::string suite;
    std::string name;
    std::string unit;
    std::uint64_t ops = 0;
    std::uint64_t checksum = 0;
    std::uint64_t tailCount = 0;
    Distribution ftl;
    Distribution stl;
    double ftlTailP50 = 0.0;
    double ftlTailP99 = 0.0;
    double ftlTailP999 = 0.0;
    double ftlTailMax = 0.0;
    double stlTailP50 = 0.0;
    double stlTailP99 = 0.0;
    double stlTailP999 = 0.0;
    double stlTailMax = 0.0;
    double speedup = 0.0;
};

const char* JsonEscape(const std::string& input, std::string& storage) {
    storage.clear();
    for (char c : input) {
        switch (c) {
            case '\\': storage += "\\\\"; break;
            case '"': storage += "\\\""; break;
            case '\n': storage += "\\n"; break;
            case '\r': storage += "\\r"; break;
            case '\t': storage += "\\t"; break;
            default: storage.push_back(c); break;
        }
    }
    return storage.c_str();
}

bool MatchesFilter(const Options& options, const BenchCase& item) {
    if (options.filterSuite != nullptr &&
        std::strcmp(options.filterSuite, item.suite) != 0) {
        return false;
    }
    if (options.filterCase != nullptr &&
        std::strcmp(options.filterCase, item.name) != 0) {
        return false;
    }
    return true;
}

double MaxOf(const std::vector<double>& values) {
    double result = 0.0;
    for (double value : values) {
        if (value > result) {
            result = value;
        }
    }
    return result;
}

bool ExecuteCase(const BenchCase& item, const Options& options,
                 CaseReport& report, std::string& error) {
    RunResult warmFtl;
    RunResult warmStl;
    item.ftl(warmFtl);
    item.stl(warmStl);
    if (warmFtl.checksum != warmStl.checksum) {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      "warmup checksum mismatch: ftl=0x%016" PRIx64
                      " stl=0x%016" PRIx64,
                      warmFtl.checksum, warmStl.checksum);
        error = buffer;
        return false;
    }
    if (warmFtl.ops == 0 || warmFtl.ops != warmStl.ops) {
        char buffer[160];
        std::snprintf(buffer, sizeof(buffer),
                      "invalid ops: ftl=%" PRIu64 " stl=%" PRIu64,
                      warmFtl.ops, warmStl.ops);
        error = buffer;
        return false;
    }

    VariantData data[2];
    for (int trial = 0; trial < options.trials; ++trial) {
        for (int order = 0; order < 2; ++order) {
            const int slot = ((trial & 1) == 0) ? order : (1 - order);
            RunResult result;
            const auto start = Clock::now();
            if (slot == 0) {
                item.ftl(result);
            } else {
                item.stl(result);
            }
            const auto end = Clock::now();
            if (result.checksum != warmFtl.checksum) {
                char buffer[256];
                std::snprintf(buffer, sizeof(buffer),
                              "%s checksum changed in trial %d",
                              slot == 0 ? "ftl" : "stl", trial);
                error = buffer;
                return false;
            }
            if (result.ops == 0 || result.ops != warmFtl.ops) {
                char buffer[256];
                std::snprintf(buffer, sizeof(buffer),
                              "%s ops changed in trial %d",
                              slot == 0 ? "ftl" : "stl", trial);
                error = buffer;
                return false;
            }
            const double ns =
                ElapsedNs(start, end) / static_cast<double>(result.ops);
            data[slot].samples.push_back(ns);
            data[slot].ops = result.ops;
            data[slot].checksum = result.checksum;
            if (result.tailCount != 0) {
                data[slot].tailCount = result.tailCount;
                data[slot].tailP50.push_back(result.tailP50Ns);
                data[slot].tailP99.push_back(result.tailP99Ns);
                data[slot].tailP999.push_back(result.tailP999Ns);
                data[slot].tailMax.push_back(result.tailMaxNs);
            }
            if (options.verbose) {
                std::printf("TRIAL mode=%s case=%s variant=%s trial=%d "
                            "ns_per_op=%.3f checksum=0x%016" PRIx64 "\n",
                            options.mode, item.name,
                            slot == 0 ? "FTL" : "STL", trial, ns,
                            result.checksum);
            }
        }
    }

    report.suite = item.suite;
    report.name = item.name;
    report.unit = item.unit;
    report.ops = warmFtl.ops;
    report.checksum = warmFtl.checksum;
    report.ftl = Summarize(data[0].samples);
    report.stl = Summarize(data[1].samples);
    if (report.ftl.median > 0.0) {
        report.speedup = report.stl.median / report.ftl.median;
    }
    report.tailCount = data[0].tailCount;
    if (!data[0].tailP50.empty()) {
        report.ftlTailP50 = MedianOf(data[0].tailP50);
        report.ftlTailP99 = MedianOf(data[0].tailP99);
        report.ftlTailP999 = MedianOf(data[0].tailP999);
        report.ftlTailMax = MaxOf(data[0].tailMax);
        report.stlTailP50 = MedianOf(data[1].tailP50);
        report.stlTailP99 = MedianOf(data[1].tailP99);
        report.stlTailP999 = MedianOf(data[1].tailP999);
        report.stlTailMax = MaxOf(data[1].tailMax);
    }
    return true;
}

void PrintReport(const CaseReport& r, const char* mode) {
    std::printf(
        "BENCH mode=%s suite=%s case=%s unit=%s ops=%" PRIu64
        " ftl_ns=%.3f stl_ns=%.3f speedup=%.3f checksum=0x%016" PRIx64
        " ftl_median=%.3f ftl_p50=%.3f ftl_p99=%.3f ftl_p999=%.3f ftl_max=%.3f"
        " stl_median=%.3f stl_p50=%.3f stl_p99=%.3f stl_p999=%.3f stl_max=%.3f",
        mode, r.suite.c_str(), r.name.c_str(), r.unit.c_str(), r.ops,
        r.ftl.median, r.stl.median, r.speedup, r.checksum,
        r.ftl.median, r.ftl.p50, r.ftl.p99, r.ftl.p999, r.ftl.max,
        r.stl.median, r.stl.p50, r.stl.p99, r.stl.p999, r.stl.max);
    if (r.tailCount != 0) {
        std::printf(
            " tail_count=%" PRIu64
            " ftl_tail_p50=%.3f ftl_tail_p99=%.3f ftl_tail_p999=%.3f"
            " ftl_tail_max=%.3f stl_tail_p50=%.3f stl_tail_p99=%.3f"
            " stl_tail_p999=%.3f stl_tail_max=%.3f",
            r.tailCount, r.ftlTailP50, r.ftlTailP99, r.ftlTailP999,
            r.ftlTailMax, r.stlTailP50, r.stlTailP99, r.stlTailP999,
            r.stlTailMax);
    }
    std::printf("\n");
}

void WriteJson(const Options& options, const std::vector<CaseReport>& reports,
               double geomean, double arithmetic, double minSpeedup,
               double maxSpeedup, std::size_t wins, bool passed) {
    if (options.jsonPath == nullptr) {
        return;
    }
    FILE* file = std::fopen(options.jsonPath, "wb");
    if (file == nullptr) {
        std::fprintf(stderr, "cannot open json output: %s\n", options.jsonPath);
        return;
    }
    std::string escapedMode;
    std::fprintf(file, "{\n  \"mode\": \"%s\",\n  \"trials\": %d,\n",
                 JsonEscape(options.mode, escapedMode), options.trials);
    std::fprintf(file, "  \"cases\": [\n");
    for (std::size_t i = 0; i < reports.size(); ++i) {
        const CaseReport& r = reports[i];
        std::string suiteEsc;
        std::string nameEsc;
        std::string unitEsc;
        std::fprintf(
            file,
            "    {\"suite\":\"%s\",\"case\":\"%s\",\"unit\":\"%s\","
            "\"ops\":%" PRIu64 ",\"checksum\":\"0x%016" PRIx64 "\","
            "\"ftl\":{\"ns_per_op\":%.3f,\"median\":%.3f,\"p50\":%.3f,"
            "\"p99\":%.3f,\"p99_9\":%.3f,\"max\":%.3f},"
            "\"stl\":{\"ns_per_op\":%.3f,\"median\":%.3f,\"p50\":%.3f,"
            "\"p99\":%.3f,\"p99_9\":%.3f,\"max\":%.3f},"
            "\"speedup\":%.3f",
            JsonEscape(r.suite, suiteEsc),
            JsonEscape(r.name, nameEsc),
            JsonEscape(r.unit, unitEsc), r.ops, r.checksum,
            r.ftl.median, r.ftl.median, r.ftl.p50, r.ftl.p99, r.ftl.p999,
            r.ftl.max, r.stl.median, r.stl.median, r.stl.p50, r.stl.p99,
            r.stl.p999, r.stl.max, r.speedup);
        if (r.tailCount != 0) {
            std::fprintf(
                file,
                ",\"tail_count\":%" PRIu64
                ",\"ftl_tail\":{\"p50\":%.3f,\"p99\":%.3f,\"p99_9\":%.3f,"
                "\"max\":%.3f},\"stl_tail\":{\"p50\":%.3f,\"p99\":%.3f,"
                "\"p99_9\":%.3f,\"max\":%.3f}",
                r.tailCount, r.ftlTailP50, r.ftlTailP99, r.ftlTailP999,
                r.ftlTailMax, r.stlTailP50, r.stlTailP99, r.stlTailP999,
                r.stlTailMax);
        }
        std::fprintf(file, "}%s\n", (i + 1 < reports.size()) ? "," : "");
    }
    std::fprintf(
        file,
        "  ],\n  \"summary\": {\"cases\":%zu,\"wins\":%zu,"
        "\"geomean_speedup\":%.3f,\"arithmetic_speedup\":%.3f,"
        "\"min_speedup\":%.3f,\"max_speedup\":%.3f,\"passed\":%s}\n}\n",
        reports.size(), wins, geomean, arithmetic, minSpeedup, maxSpeedup,
        passed ? "true" : "false");
    std::fclose(file);
}

} // namespace

int RunAll(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        auto nextValue = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing value for %s\n", arg);
                std::exit(2);
            }
            return argv[++i];
        };
        if (std::strcmp(arg, "--trials") == 0) {
            options.trials = std::atoi(nextValue());
        } else if (std::strcmp(arg, "--allow-few-trials") == 0) {
            options.allowFewTrials = true;
        } else if (std::strcmp(arg, "--list") == 0) {
            options.list = true;
        } else if (std::strcmp(arg, "--quiet") == 0) {
            options.quiet = true;
        } else if (std::strcmp(arg, "--verbose") == 0) {
            options.verbose = true;
        } else if (std::strcmp(arg, "--suite") == 0) {
            options.filterSuite = nextValue();
        } else if (std::strcmp(arg, "--case") == 0) {
            options.filterCase = nextValue();
        } else if (std::strcmp(arg, "--json") == 0) {
            options.jsonPath = nextValue();
        } else if (std::strcmp(arg, "--mode") == 0) {
            options.mode = nextValue();
        } else if (std::strcmp(arg, "--require-min") == 0) {
            options.requireMin = std::atof(nextValue());
        } else if (std::strcmp(arg, "--require-mean") == 0) {
            options.requireMean = std::atof(nextValue());
        } else {
            std::fprintf(stderr, "unknown option: %s\n", arg);
            return 2;
        }
    }
    if (options.trials < 1 ||
        (options.trials < static_cast<int>(kMinTrials) &&
         !options.allowFewTrials)) {
        std::fprintf(stderr,
                     "error: at least %zu trials required (use "
                     "--allow-few-trials only for development)\n",
                     kMinTrials);
        return 2;
    }
    if (options.trials < static_cast<int>(kMinTrials)) {
        std::fprintf(stderr,
                     "WARNING: %d trials is below reportable minimum %zu\n",
                     options.trials, kMinTrials);
    }

    std::vector<BenchCase> cases;
    RegisterHftCases(cases);
    RegisterHighloadCases(cases);
    RegisterGfxCases(cases);
    RegisterGuiCases(cases);
    RegisterDriverCases(cases);
    RegisterTortureCases(cases);
    RegisterSfCases(cases);

    if (options.list) {
        for (const BenchCase& item : cases) {
            std::printf("%s %s\n", item.suite, item.name);
        }
        return 0;
    }

    std::vector<CaseReport> reports;
    bool checksumOk = true;
    for (const BenchCase& item : cases) {
        if (!MatchesFilter(options, item)) {
            continue;
        }
        CaseReport report;
        std::string error;
        if (!ExecuteCase(item, options, report, error)) {
            std::fprintf(stderr, "FAIL case=%s: %s\n", item.name,
                         error.c_str());
            checksumOk = false;
            continue;
        }
        reports.push_back(report);
        if (!options.quiet) {
            PrintReport(report, options.mode);
        }
    }
    if (reports.empty()) {
        std::fprintf(stderr, "error: no benchmark cases matched\n");
        return 2;
    }

    double logSum = 0.0;
    double arithmeticSum = 0.0;
    double minSpeedup = 1.0e30;
    double maxSpeedup = 0.0;
    std::size_t wins = 0;
    for (const CaseReport& report : reports) {
        const double speedup = report.speedup > 1.0e-9 ? report.speedup : 1.0e-9;
        logSum += std::log(speedup);
        arithmeticSum += report.speedup;
        if (report.speedup < minSpeedup) {
            minSpeedup = report.speedup;
        }
        if (report.speedup > maxSpeedup) {
            maxSpeedup = report.speedup;
        }
        if (report.speedup >= 1.0) {
            ++wins;
        }
    }
    const double geomean = std::exp(logSum / static_cast<double>(reports.size()));
    const double arithmetic = arithmeticSum / static_cast<double>(reports.size());
    bool passed = checksumOk;
    if (options.requireMin > 0.0 && minSpeedup < options.requireMin) {
        passed = false;
    }
    if (options.requireMean > 0.0 && arithmetic < options.requireMean) {
        passed = false;
    }
    std::printf(
        "SUMMARY mode=%s cases=%zu wins=%zu geomean=%.3f arithmetic=%.3f "
        "min=%.3f max=%.3f checksums=%s threshold=%s\n",
        options.mode, reports.size(), wins, geomean, arithmetic, minSpeedup,
        maxSpeedup, checksumOk ? "OK" : "MISMATCH",
        passed ? "PASS" : "FAIL");
    WriteJson(options, reports, geomean, arithmetic, minSpeedup, maxSpeedup,
              wins, passed);
    return passed ? 0 : 1;
}

} // namespace ftlbench

int main(int argc, char** argv) {
    return ftlbench::RunAll(argc, argv);
}
