#pragma once

#include "ob/events.hpp"
#include "ob/types.hpp"

#include <array>
#include <cstdint>
#include <type_traits>

namespace ob
{
#pragma region Message

    // Kind of request.
    enum class MessageType : std::uint8_t
    {
        Add,
        Cancel,
        Modify,
    };

    // One request sent to a book, exactly as stored in a flow file. No padding, so equal messages are equal bytes.
    struct Message
    {
        OrderId      id        = 0;                // Order concerned.
        Price        price     = 0;                // Add: limit price. Modify: new price. Cancel: 0.
        Qty          qty       = 0;                // Add: quantity. Modify: new open quantity. Cancel: 0.
        MessageType  type      = MessageType::Add; // Request to perform.
        Side         side      = Side::Buy;        // Add only.
        OrderType    orderType = OrderType::Limit; // Add only.
        std::uint8_t reserved  = 0;                // Always 0.

        bool operator==(const Message&) const = default;
    };
    static_assert(sizeof(Message) == 24 && std::has_unique_object_representations_v<Message>);

    // Performs the request on a book.
    template <typename Book>
    Events apply(Book& book, const Message& message)
    {
        switch (message.type) {
        case MessageType::Cancel:
            return book.cancel(message.id);
        case MessageType::Modify:
            return book.modify(message.id, message.price, message.qty);
        case MessageType::Add:
            break;
        }
        return book.add({.id    = message.id,
                         .side  = message.side,
                         .price = message.price,
                         .qty   = message.qty,
                         .type  = message.orderType});
    }

#pragma endregion

#pragma region File header

    // First 64 bytes of a flow file. Messages follow, little-endian. Everything a replay needs is in the file.
    struct FlowHeader
    {
        static constexpr std::array<char, 8> kMagic{'O', 'B', 'F', 'L', 'O', 'W', '\0', '\0'};
        static constexpr std::uint32_t       kVersion = 1;

        std::array<char, 8> magic        = kMagic;          // Identifies the format.
        std::uint32_t       version      = kVersion;        // Incremented when the layout changes.
        std::uint32_t       messageSize  = sizeof(Message); // Guards against a layout mismatch.
        std::uint64_t       messageCount = 0;               // Messages in the file, warm-up included.
        std::uint64_t       warmupCount  = 0;               // First messages, which fill the book and are not timed.
        std::uint64_t       seed         = 0;               // Seed the flow was generated from.
        Price               minPrice     = 0;               // Limits of the book the flow was made for.
        Price               maxPrice     = 0;
        std::uint64_t       maxOrders    = 0;

        // Limits to create the book with.
        [[nodiscard]] BookConfig bookConfig() const noexcept
        {
            return {.minPrice = minPrice, .maxPrice = maxPrice, .maxOrders = maxOrders};
        }

        bool operator==(const FlowHeader&) const = default;
    };
    static_assert(sizeof(FlowHeader) == 64 && std::has_unique_object_representations_v<FlowHeader>);

#pragma endregion
}
