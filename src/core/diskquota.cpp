#include "diskquota.h"

#include <algorithm>

#include "importpolicy.h"

namespace berryreader {
namespace core {

namespace {

struct AgeOrder {
    const std::vector<DiskCacheFile> *files;

    bool operator()(std::size_t a, std::size_t b) const
    {
        const DiskCacheFile &x = (*files)[a];
        const DiskCacheFile &y = (*files)[b];
        if (x.modifiedSecs != y.modifiedSecs) {
            return x.modifiedSecs < y.modifiedSecs;
        }
        return x.name < y.name;
    }
};

/** Splits on '/'; false for an empty, "." or ".." segment or a backslash. */
bool splitSafe(const std::string &path, std::vector<std::string> *segments)
{
    if (path.empty() || path[0] == '/' || path.find('\\') != std::string::npos ||
        path.find(':') != std::string::npos) {
        return false;
    }
    std::string::size_type start = 0;
    while (true) {
        const std::string::size_type slash = path.find('/', start);
        const std::string part = path.substr(
            start, slash == std::string::npos ? std::string::npos : slash - start);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        segments->push_back(part);
        if (slash == std::string::npos) {
            return true;
        }
        start = slash + 1;
    }
}

} // namespace

DiskQuotaPlan planDiskQuota(const std::vector<DiskCacheFile> &files, unsigned long long quotaBytes,
                            std::size_t maxFiles, const std::string &keepName)
{
    DiskQuotaPlan plan;
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < files.size(); ++i) {
        plan.totalBytes += files[i].bytes;
        order.push_back(i);
    }
    AgeOrder byAge;
    byAge.files = &files;
    std::sort(order.begin(), order.end(), byAge);

    plan.remainingBytes = plan.totalBytes;
    plan.remainingFiles = files.size();
    for (std::size_t k = 0; k < order.size(); ++k) {
        if (plan.remainingBytes <= quotaBytes && plan.remainingFiles <= maxFiles) {
            break;
        }
        const DiskCacheFile &file = files[order[k]];
        if (!keepName.empty() && file.name == keepName) {
            continue;
        }
        plan.evict.push_back(order[k]);
        plan.remainingBytes -= file.bytes;
        --plan.remainingFiles;
    }
    return plan;
}

bool isSafeLayoutCachePath(const std::string &relativePath)
{
    std::vector<std::string> seg;
    if (!splitSafe(relativePath, &seg) || seg.size() < 4) {
        return false;
    }
    return seg[0] == "library" && isValidBookId(seg[1]) && seg[2] == "cache" &&
           seg[3] == "layout";
}

bool isProtectedStoragePath(const std::string &relativePath)
{
    std::vector<std::string> seg;
    if (!splitSafe(relativePath, &seg)) {
        return true;
    }
    if (seg[0] == "db" || seg[0] == "fonts" || seg[0] == "covers") {
        return true;
    }
    return seg.size() >= 3 && seg[0] == "library" && seg[2] == "original";
}

bool isLayoutCacheFileName(const std::string &name)
{
    const std::string suffix = ".blc";
    if (name.size() <= suffix.size() || name.size() > 160 ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
        return false;
    }
    for (std::string::size_type i = 0; i + suffix.size() < name.size(); ++i) {
        const char c = name[i];
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                        (c >= 'A' && c <= 'Z') || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

} // namespace core
} // namespace berryreader
