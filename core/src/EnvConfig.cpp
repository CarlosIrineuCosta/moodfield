#include <moodfield/EnvConfig.h>

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace moodfield
{
static std::string_view trim (std::string_view s)
{
    const auto first = s.find_first_not_of (" \t\r");
    if (first == std::string_view::npos)
        return {};
    return s.substr (first, s.find_last_not_of (" \t\r") - first + 1);
}

static std::string readProcessEnvironment (const std::string& name)
{
   #ifdef _MSC_VER
    char* raw = nullptr;
    std::size_t size = 0;
    if (_dupenv_s (&raw, &size, name.c_str()) != 0 || raw == nullptr)
        return {};
    std::string value (raw);
    std::free (raw);
    return value;
   #else
    const auto* raw = std::getenv (name.c_str());
    return raw != nullptr ? std::string (raw) : std::string();
   #endif
}

EnvConfig::EnvConfig (Lookup realEnvironment)
    : environment (realEnvironment ? std::move (realEnvironment) : Lookup (readProcessEnvironment))
{
}

void EnvConfig::addText (std::string_view text)
{
    if (text.starts_with ("\xEF\xBB\xBF"))
        text.remove_prefix (3);

    while (! text.empty())
    {
        const auto end = text.find ('\n');
        const auto line = trim (text.substr (0, end));
        text = end == std::string_view::npos ? std::string_view {} : text.substr (end + 1);

        const auto equals = line.find ('=');
        if (line.empty() || line.front() == '#' || equals == std::string_view::npos)
            continue;

        const auto name = trim (line.substr (0, equals));
        auto value = trim (line.substr (equals + 1));

        if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
            value = value.substr (1, value.size() - 2);

        // An empty value does not hide a value from a later file.
        if (! name.empty() && ! value.empty())
            values.try_emplace (std::string (name), value);
    }
}

bool EnvConfig::addFile (const std::filesystem::path& file)
{
    std::ifstream stream (file, std::ios::binary);
    if (! stream)
        return false;

    std::ostringstream text;
    text << stream.rdbuf();
    addText (text.str());
    return true;
}

std::string EnvConfig::get (const std::string& name, const std::string& fallback) const
{
    if (auto real = environment (name); ! real.empty())
        return real;

    const auto found = values.find (name);
    return found != values.end() ? found->second : fallback;
}

int EnvConfig::getInt (const std::string& name, int fallback) const
{
    const auto text = get (name);
    int value = 0;
    const auto [end, error] = std::from_chars (text.data(), text.data() + text.size(), value);
    return error == std::errc {} && end == text.data() + text.size() ? value : fallback;
}
}
