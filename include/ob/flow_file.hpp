#pragma once

#include "ob/flow.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

namespace ob
{
#pragma region MappedFile

    // Read-only view of a whole file, mapped in memory: the system loads pages on demand, without any copy.
    class MappedFile
    {
    public:
        // Throws std::runtime_error if the file cannot be opened or mapped.
        explicit MappedFile(const std::filesystem::path& path);
        ~MappedFile();

        MappedFile(const MappedFile&)            = delete;
        MappedFile& operator=(const MappedFile&) = delete;

        // Content of the file.
        [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return {m_data, m_size}; }

    private:
        const std::byte* m_data = nullptr; // Start of the mapping.
        std::size_t      m_size = 0;       // Size of the file.
    };

#pragma endregion

#pragma region FlowReader

    // Opens a flow file for replay.
    class FlowReader
    {
    public:
        // Checks the header and every message, which also loads all the pages: the replay itself never waits for the
        // disk. Throws std::runtime_error if the file is not a valid flow.
        explicit FlowReader(const std::filesystem::path& path);

        [[nodiscard]] const FlowHeader&        header() const noexcept { return m_header; }     // Description.
        [[nodiscard]] std::span<const Message> messages() const noexcept { return m_messages; } // All messages.

        // Messages that fill the book, then messages to measure.
        [[nodiscard]] std::span<const Message> warmup() const noexcept
        {
            return m_messages.first(m_header.warmupCount);
        }
        [[nodiscard]] std::span<const Message> measured() const noexcept
        {
            return m_messages.subspan(m_header.warmupCount);
        }

    private:
        MappedFile               m_file;     // Keeps the mapping alive.
        FlowHeader               m_header;   // Copy of the header.
        std::span<const Message> m_messages; // Messages inside the mapping.
    };

#pragma endregion

#pragma region FlowWriter

    // Writes a flow file, message by message.
    class FlowWriter
    {
    public:
        // Creates the file and writes the header. Throws std::runtime_error on failure.
        FlowWriter(const std::filesystem::path& path, const FlowHeader& header);

        // Appends one message.
        void write(const Message& message);

        // Writes what is still buffered. Throws std::runtime_error if anything failed since the beginning.
        void finish();

    private:
        void flush(); // Sends the buffer to the file.

        std::ofstream        m_file;   // Output.
        std::vector<Message> m_buffer; // Messages waiting to be written.
    };

#pragma endregion
}
