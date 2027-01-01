#pragma once

#include "ob/types.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace ob
{
#pragma region Event

    // Kind of answer given by the engine.
    enum class EventType : std::uint8_t
    {
        Ack,    // Order accepted, or modification applied.
        Trade,  // Execution between the incoming order and a resting one.
        Cancel, // Quantity removed without trading.
        Reject, // Request refused: the book did not change.
    };

    // Why a request was refused.
    enum class RejectReason : std::uint8_t
    {
        None,            // Not a rejection.
        ZeroQuantity,    // Quantity must be positive.
        PriceOutOfRange, // Limit price outside the range of the book.
        DuplicateId,     // An order with this id is already resting.
        UnknownId,       // No resting order has this id.
        BookFull,        // The maximum number of resting orders is reached.
    };

    // One output message. A flat 32-byte record: two per cache line, comparable and hashable field by field.
    struct Event
    {
        OrderId      id      = 0;                  // Order the request is about (the aggressor for a trade).
        OrderId      makerId = 0;                  // Trade only: resting order that was hit.
        Price        price   = 0;                  // Execution price for a trade, limit price otherwise.
        Qty          qty     = 0;                  // Quantity accepted, traded or cancelled.
        EventType    type    = EventType::Ack;     // Kind of event.
        Side         side    = Side::Buy;          // Side of the order named by id.
        RejectReason reason  = RejectReason::None; // Reject only: cause of the refusal.

        bool operator==(const Event&) const = default;
    };
    static_assert(sizeof(Event) == 32, "two events must fit in a cache line");

    // Events produced by one request, in order. Valid until the next request on the same book.
    using Events = std::span<const Event>;

    // Human-readable names, for logs and test messages.
    [[nodiscard]] std::string_view eventTypeName(EventType type) noexcept;
    [[nodiscard]] std::string_view rejectReasonName(RejectReason reason) noexcept;

#pragma endregion

#pragma region EventBuffer

    // Output buffer of a book, allocated once. The engine writes plain records here instead of calling back.
    class EventBuffer
    {
    public:
        // Sized for the worst request: an order that trades with every resting order, plus its ack and its cancel.
        explicit EventBuffer(std::size_t maxOrders)
            : m_events(maxOrders + 2)
        {
        }

        // Forgets the events of the previous request.
        void clear() noexcept { m_count = 0; }

        // Records that an order was accepted or modified.
        void ack(const Order& order) noexcept
        {
            push({.id = order.id, .price = order.price, .qty = order.qty, .type = EventType::Ack, .side = order.side});
        }

        // Records an execution of taker against maker, at the maker's price.
        void trade(const Order& taker, const Order& maker, Qty qty) noexcept
        {
            push({.id      = taker.id,
                  .makerId = maker.id,
                  .price   = maker.price,
                  .qty     = qty,
                  .type    = EventType::Trade,
                  .side    = taker.side});
        }

        // Records that the open quantity of an order was removed.
        void cancel(const Order& order) noexcept
        {
            push({.id    = order.id,
                  .price = order.price,
                  .qty   = order.qty,
                  .type  = EventType::Cancel,
                  .side  = order.side});
        }

        // Records that a request on the given id was refused.
        void reject(OrderId id, RejectReason reason) noexcept
        {
            push({.id = id, .type = EventType::Reject, .reason = reason});
        }

        // Events recorded since the last clear().
        [[nodiscard]] Events view() const noexcept { return {m_events.data(), m_count}; }

    private:
        // Appends one event. The capacity covers the worst case, so there is no growth path.
        void push(const Event& event) noexcept
        {
            assert(m_count < m_events.size());

            // Field by field: copying the whole record at once would read back in wide blocks what was just written in
            // small ones, and the processor stalls on that.
            Event& target  = m_events[m_count++];
            target.id      = event.id;
            target.makerId = event.makerId;
            target.price   = event.price;
            target.qty     = event.qty;
            target.type    = event.type;
            target.side    = event.side;
            target.reason  = event.reason;
        }

        std::vector<Event> m_events;    // Storage, never resized.
        std::size_t        m_count = 0; // Number of valid events.
    };

#pragma endregion
}
