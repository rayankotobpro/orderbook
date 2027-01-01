#include "ob/events.hpp"

namespace ob
{
    std::string_view eventTypeName(EventType type) noexcept
    {
        switch (type) {
        case EventType::Ack:
            return "Ack";
        case EventType::Trade:
            return "Trade";
        case EventType::Cancel:
            return "Cancel";
        case EventType::Reject:
            return "Reject";
        }
        return "?";
    }

    std::string_view rejectReasonName(RejectReason reason) noexcept
    {
        switch (reason) {
        case RejectReason::None:
            return "None";
        case RejectReason::ZeroQuantity:
            return "ZeroQuantity";
        case RejectReason::PriceOutOfRange:
            return "PriceOutOfRange";
        case RejectReason::DuplicateId:
            return "DuplicateId";
        case RejectReason::UnknownId:
            return "UnknownId";
        case RejectReason::BookFull:
            return "BookFull";
        }
        return "?";
    }
}
