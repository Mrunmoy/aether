#include "FrameIO.h"

namespace aether::ipc
{

    int readFrameAlloc(IpcRing *ring, FrameHeader *header, std::vector<uint8_t> *payload)
    {
        if (ring == nullptr || header == nullptr || payload == nullptr)
        {
            return IPC_ERR_INVALID_ARGUMENT;
        }

        FrameHeader hdr{};
        if (!peekFrameHeader(ring, &hdr))
        {
            return IPC_ERR_DISCONNECTED;
        }

        // Guard against integer overflow in the totalBytes computation.
        if (hdr.payloadBytes > kMaxPayload)
        {
            return IPC_ERR_DISCONNECTED;
        }

        uint32_t totalBytes = static_cast<uint32_t>(sizeof(FrameHeader)) + hdr.payloadBytes;
        if (ring->readAvailable() < totalBytes)
        {
            return IPC_ERR_DISCONNECTED;
        }

        // Consume header
        if (!ring->skip(sizeof(FrameHeader)))
        {
            return IPC_ERR_DISCONNECTED;
        }

        // Read payload
        payload->resize(hdr.payloadBytes);
        if (hdr.payloadBytes > 0)
        {
            if (!ring->read(payload->data(), hdr.payloadBytes))
            {
                return IPC_ERR_DISCONNECTED;
            }
        }

        *header = hdr;
        return IPC_SUCCESS;
    }

} // namespace aether::ipc
