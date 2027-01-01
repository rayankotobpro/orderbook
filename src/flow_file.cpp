#include "ob/flow_file.hpp"

#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
#else
    #include <fcntl.h>
    #include <sys/mman.h>
    #include <sys/stat.h>
    #include <unistd.h>
#endif

static_assert(std::endian::native == std::endian::little, "flow files are little-endian and read without conversion");

namespace ob
{
    namespace
    {
        constexpr std::size_t kWriteBatch = 16'384; // Messages written at once.

        [[noreturn]] void fail(const std::filesystem::path& path, const char* problem)
        {
            throw std::runtime_error(path.string() + ": " + problem);
        }

        // True if every field holds a value that the replay can use.
        bool isValid(const Message& message) noexcept
        {
            return message.type <= MessageType::Modify && message.side <= Side::Sell &&
                   message.orderType <= OrderType::ImmediateOrCancel && message.reserved == 0;
        }
    }

#pragma region MappedFile

#if defined(_WIN32)
    MappedFile::MappedFile(const std::filesystem::path& path)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            fail(path, "cannot open the file");

        LARGE_INTEGER size{};
        const bool    hasSize = GetFileSizeEx(file, &size) != 0 && size.QuadPart > 0;
        const HANDLE  mapping = hasSize ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
        void*         data    = mapping != nullptr ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;

        // The view keeps the file and the mapping alive: both handles can be closed now.
        if (mapping != nullptr)
            CloseHandle(mapping);
        CloseHandle(file);
        if (data == nullptr)
            fail(path, "cannot map the file (is it empty?)");
        m_data = static_cast<const std::byte*>(data);
        m_size = static_cast<std::size_t>(size.QuadPart);
    }

    MappedFile::~MappedFile()
    {
        UnmapViewOfFile(m_data);
    }
#else
    MappedFile::MappedFile(const std::filesystem::path& path)
    {
        const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (file < 0)
            fail(path, "cannot open the file");

        struct stat info{};
        const bool  hasSize = ::fstat(file, &info) == 0 && info.st_size > 0;
        const auto  size    = hasSize ? static_cast<std::size_t>(info.st_size) : 0;
        void*       data    = hasSize ? ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0) : MAP_FAILED;

        // The mapping keeps the file alive: the descriptor can be closed now.
        ::close(file);
        if (data == MAP_FAILED)
            fail(path, "cannot map the file (is it empty?)");
        m_data = static_cast<const std::byte*>(data);
        m_size = size;
    }

    MappedFile::~MappedFile()
    {
        ::munmap(const_cast<std::byte*>(m_data), m_size);
    }
#endif

#pragma endregion

#pragma region FlowReader

    FlowReader::FlowReader(const std::filesystem::path& path)
        : m_file(path)
    {
        const std::span<const std::byte> bytes = m_file.bytes();
        if (bytes.size() < sizeof(FlowHeader))
            fail(path, "too short to be a flow file");
        std::memcpy(&m_header, bytes.data(), sizeof(FlowHeader));

        if (m_header.magic != FlowHeader::kMagic)
            fail(path, "not a flow file");
        if (m_header.version != FlowHeader::kVersion || m_header.messageSize != sizeof(Message))
            fail(path, "unsupported version of the flow format");

        const std::size_t payload = bytes.size() - sizeof(FlowHeader);
        if (payload % sizeof(Message) != 0 || payload / sizeof(Message) != m_header.messageCount ||
            m_header.warmupCount > m_header.messageCount)
            fail(path, "truncated or inconsistent flow file");
        if (m_header.minPrice > m_header.maxPrice)
            fail(path, "invalid price range");

        // The mapping is page-aligned and the header is 64 bytes long, so the messages are correctly aligned.
        const auto* first = reinterpret_cast<const Message*>(bytes.data() + sizeof(FlowHeader));
        m_messages        = {first, static_cast<std::size_t>(m_header.messageCount)};
        for (const Message& message : m_messages)
            if (!isValid(message))
                fail(path, "invalid message");
    }

#pragma endregion

#pragma region FlowWriter

    FlowWriter::FlowWriter(const std::filesystem::path& path, const FlowHeader& header)
        : m_file(path, std::ios::binary | std::ios::trunc)
    {
        if (!m_file)
            fail(path, "cannot create the file");
        m_file.write(reinterpret_cast<const char*>(&header), sizeof(header));
        m_buffer.reserve(kWriteBatch);
    }

    void FlowWriter::write(const Message& message)
    {
        m_buffer.push_back(message);
        if (m_buffer.size() == kWriteBatch)
            flush();
    }

    void FlowWriter::finish()
    {
        flush();
        m_file.flush();
        if (!m_file)
            throw std::runtime_error("cannot write the flow file (is the disk full?)");
    }

    void FlowWriter::flush()
    {
        const auto size = static_cast<std::streamsize>(m_buffer.size() * sizeof(Message));
        m_file.write(reinterpret_cast<const char*>(m_buffer.data()), size);
        m_buffer.clear();
    }

#pragma endregion
}
