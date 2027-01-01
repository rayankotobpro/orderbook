#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// Minimal "--name value" parser shared by the command-line tools.
class CommandLine
{
public:
    // Splits the arguments into options and positional values. known lists the accepted options, without the dashes.
    // Throws std::invalid_argument on an unknown option or a missing value.
    CommandLine(std::span<const char* const> arguments, const std::vector<std::string_view>& known)
    {
        for (std::size_t i = 1; i < arguments.size(); ++i) {
            const std::string_view argument = arguments[i];
            if (!argument.starts_with("--")) {
                m_positional.emplace_back(argument);
                continue;
            }
            const std::string_view name = argument.substr(2);
            if (std::ranges::find(known, name) == known.end())
                throw std::invalid_argument("unknown option " + std::string(argument));
            if (i + 1 == arguments.size())
                throw std::invalid_argument("missing value after " + std::string(argument));
            m_options.insert_or_assign(std::string(name), std::string(arguments[++i]));
        }
    }

    // Arguments that are not options, in order.
    [[nodiscard]] const std::vector<std::string>& positional() const noexcept { return m_positional; }

    // Text value of an option, or fallback.
    [[nodiscard]] std::string text(const std::string& name, const std::string& fallback) const
    {
        const auto entry = m_options.find(name);
        return entry == m_options.end() ? fallback : entry->second;
    }

    // Unsigned value of an option, or fallback. Throws std::invalid_argument if it is not a number.
    template <typename T>
    [[nodiscard]] T number(const std::string& name, T fallback) const
    {
        const auto entry = m_options.find(name);
        if (entry == m_options.end())
            return fallback;
        const std::string& value = entry->second;
        T                  result{};
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
        if (error != std::errc{} || end != value.data() + value.size())
            throw std::invalid_argument("--" + name + " expects a positive number, got " + value);
        return result;
    }

private:
    std::vector<std::string>           m_positional; // Positional arguments.
    std::map<std::string, std::string> m_options;    // Option name to value.
};
