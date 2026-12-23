#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace moodfield
{
/** Settings from .env files. Earlier files win. Real environment variables win over all files. */
class EnvConfig
{
public:
    using Lookup = std::function<std::string (const std::string&)>;

    /** The default lookup reads the process environment. Tests pass their own. */
    explicit EnvConfig (Lookup realEnvironment = {});

    void addText (std::string_view text);
    bool addFile (const std::filesystem::path& file);

    std::string get (const std::string& name, const std::string& fallback = {}) const;
    int getInt (const std::string& name, int fallback) const;

private:
    Lookup environment;
    std::map<std::string, std::string> values;
};
}
