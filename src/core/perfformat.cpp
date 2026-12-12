#include "perfformat.h"

#include <sstream>

namespace berryreader {
namespace core {

std::string formatPerfLine(const std::string &name, const std::vector<PerfField> &fields)
{
    std::string out = name;
    for (std::string::size_type i = 0; i < out.size(); ++i) {
        if (out[i] == ' ') {
            out[i] = '_';
        }
    }
    for (std::vector<PerfField>::size_type i = 0; i < fields.size(); ++i) {
        std::ostringstream value;
        value << fields[i].second;
        out += " " + fields[i].first + "=" + value.str();
    }
    return out;
}

std::string formatPerfMs(const std::string &name, long long ms)
{
    std::vector<PerfField> fields;
    fields.push_back(PerfField("ms", ms));
    return formatPerfLine(name, fields);
}

} // namespace core
} // namespace berryreader
