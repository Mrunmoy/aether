// SPDX-License-Identifier: MIT
#include "aether/hosted.h"
#include "aether/core/rpc.hpp"
#include "aether/transports/linux_ipc.hpp"
#include <cstdint>
#include <limits>
#include <new>
using namespace aether::core;
using namespace aether::transports;
namespace
{
static_assert(static_cast<int>(ipc_status::ok) == AETHER_HOST_OK);
static_assert(static_cast<int>(ipc_status::pending) == AETHER_HOST_PENDING);
static_assert(static_cast<int>(ipc_status::invalid_argument) == AETHER_HOST_INVALID_ARGUMENT);
static_assert(static_cast<int>(ipc_status::invalid_state) == AETHER_HOST_INVALID_STATE);
static_assert(static_cast<int>(ipc_status::permission_denied) == AETHER_HOST_PERMISSION_DENIED);
static_assert(static_cast<int>(ipc_status::protocol_error) == AETHER_HOST_PROTOCOL_ERROR);
static_assert(static_cast<int>(ipc_status::peer_closed) == AETHER_HOST_PEER_CLOSED);
static_assert(static_cast<int>(ipc_status::timed_out) == AETHER_HOST_TIMED_OUT);
static_assert(static_cast<int>(ipc_status::system_error) == AETHER_HOST_SYSTEM_ERROR);
aether_host_status convert(ipc_status value) noexcept
{
    return static_cast<aether_host_status>(value);
}
static_assert(static_cast<int>(shared_status::ok) == AETHER_HOST_PUBLISHED);
static_assert(static_cast<int>(shared_status::invalid_argument) ==
              AETHER_HOST_PUB_INVALID_ARGUMENT);
static_assert(static_cast<int>(shared_status::invalid_layout) == AETHER_HOST_INVALID_LAYOUT);
static_assert(static_cast<int>(shared_status::stale_generation) ==
              AETHER_HOST_PUB_STALE_GENERATION);
static_assert(static_cast<int>(shared_status::full) == AETHER_HOST_FULL);
static_assert(static_cast<int>(shared_status::empty) == AETHER_HOST_EMPTY);
static_assert(static_cast<int>(shared_status::closed) == AETHER_HOST_CLOSED);
static_assert(static_cast<int>(shared_status::insufficient_capacity) ==
              AETHER_HOST_INSUFFICIENT_CAPACITY);
aether_host_publication convert(shared_status value) noexcept
{
    return static_cast<aether_host_publication>(value);
}
static_assert(static_cast<int>(error::ok) == AETHER_HOST_ERROR_OK);
static_assert(static_cast<int>(error::invalid_argument) == AETHER_HOST_ERROR_INVALID_ARGUMENT);
static_assert(static_cast<int>(error::full) == AETHER_HOST_ERROR_FULL);
static_assert(static_cast<int>(error::empty) == AETHER_HOST_ERROR_EMPTY);
static_assert(static_cast<int>(error::closed) == AETHER_HOST_ERROR_CLOSED);
static_assert(static_cast<int>(error::stale_generation) == AETHER_HOST_ERROR_STALE_GENERATION);
static_assert(static_cast<int>(error::insufficient_capacity) ==
              AETHER_HOST_ERROR_INSUFFICIENT_CAPACITY);
static_assert(static_cast<int>(error::busy) == AETHER_HOST_ERROR_BUSY);
static_assert(static_cast<int>(error::generation_exhausted) ==
              AETHER_HOST_ERROR_GENERATION_EXHAUSTED);
static_assert(static_cast<int>(error::transport_failure) == AETHER_HOST_ERROR_TRANSPORT_FAILURE);
aether_host_error convert(error value) noexcept
{
    return static_cast<aether_host_error>(value);
}
static_assert(static_cast<int>(rpc_status::ok) == AETHER_HOST_RPC_OK);
static_assert(static_cast<int>(rpc_status::invalid_argument) == AETHER_HOST_RPC_INVALID_ARGUMENT);
static_assert(static_cast<int>(rpc_status::full) == AETHER_HOST_RPC_FULL);
static_assert(static_cast<int>(rpc_status::stopped) == AETHER_HOST_RPC_STOPPED);
static_assert(static_cast<int>(rpc_status::stale_generation) == AETHER_HOST_RPC_STALE_GENERATION);
static_assert(static_cast<int>(rpc_status::identity_exhausted) ==
              AETHER_HOST_RPC_IDENTITY_EXHAUSTED);
static_assert(static_cast<int>(rpc_status::transport_rejected) ==
              AETHER_HOST_RPC_TRANSPORT_REJECTED);
static_assert(static_cast<int>(rpc_status::unknown_request) == AETHER_HOST_RPC_UNKNOWN_REQUEST);
static_assert(static_cast<int>(rpc_status::pending) == AETHER_HOST_RPC_PENDING);
static_assert(static_cast<int>(rpc_status::insufficient_capacity) ==
              AETHER_HOST_RPC_INSUFFICIENT_CAPACITY);
static_assert(static_cast<int>(rpc_status::contract_mismatch) == AETHER_HOST_RPC_CONTRACT_MISMATCH);
static_assert(static_cast<int>(rpc_status::duplicate_response) ==
              AETHER_HOST_RPC_DUPLICATE_RESPONSE);
static_assert(static_cast<int>(rpc_status::late_response) == AETHER_HOST_RPC_LATE_RESPONSE);
static_assert(static_cast<int>(rpc_status::clock_regressed) == AETHER_HOST_RPC_CLOCK_REGRESSED);
aether_host_rpc_status convert(rpc_status value) noexcept
{
    return static_cast<aether_host_rpc_status>(value);
}
static_assert(static_cast<int>(rpc_state::vacant) == AETHER_HOST_RPC_VACANT);
static_assert(static_cast<int>(rpc_state::pending) == AETHER_HOST_RPC_WAITING);
static_assert(static_cast<int>(rpc_state::responded) == AETHER_HOST_RPC_RESPONDED);
static_assert(static_cast<int>(rpc_state::cancelled) == AETHER_HOST_RPC_CANCELLED);
static_assert(static_cast<int>(rpc_state::timed_out) == AETHER_HOST_RPC_TIMED_OUT);
static_assert(static_cast<int>(rpc_state::shutdown) == AETHER_HOST_RPC_SHUTDOWN);
static_assert(static_cast<int>(rpc_state::transport_failure) == AETHER_HOST_RPC_TRANSPORT_FAILURE);
aether_host_rpc_state convert(rpc_state value) noexcept
{
    return static_cast<aether_host_rpc_state>(value);
}
static_assert(static_cast<int>(ipc_state::closed) == AETHER_HOST_CONNECTION_CLOSED);
static_assert(static_cast<int>(ipc_state::connecting) == AETHER_HOST_CONNECTING);
static_assert(static_cast<int>(ipc_state::offer_wait) == AETHER_HOST_OFFER_WAIT);
static_assert(static_cast<int>(ipc_state::offer_pending) == AETHER_HOST_OFFER_PENDING);
static_assert(static_cast<int>(ipc_state::ack_pending) == AETHER_HOST_ACK_PENDING);
static_assert(static_cast<int>(ipc_state::ack_wait) == AETHER_HOST_ACK_WAIT);
static_assert(static_cast<int>(ipc_state::ready) == AETHER_HOST_READY);
static_assert(static_cast<int>(ipc_state::peer_closed) == AETHER_HOST_CONNECTION_PEER_CLOSED);
aether_host_connection_state convert(ipc_state value) noexcept
{
    return static_cast<aether_host_connection_state>(value);
}
static_assert(k_inline_capacity == AETHER_HOST_MESSAGE_CAPACITY);
static_assert(k_rpc_request_capacity == AETHER_HOST_REQUEST_CAPACITY);
static_assert(k_rpc_response_capacity == AETHER_HOST_RESPONSE_CAPACITY);
aether_host_send_result
unattempted(aether_host_error error = AETHER_HOST_ERROR_INVALID_ARGUMENT) noexcept
{
    return {error, 0, AETHER_HOST_PUB_INVALID_ARGUMENT, AETHER_HOST_PENDING};
}
bool bytes_valid(const void *pointer, std::size_t size) noexcept
{
    return size == 0 || pointer;
}
template <class T> aether_host_requirement requirement() noexcept
{
    return {AETHER_HOST_OK, sizeof(T), alignof(T)};
}
aether_host_status check_storage(void *storage, std::size_t size,
                                 aether_host_requirement needed) noexcept
{
    if (needed.status != AETHER_HOST_OK || !storage ||
        reinterpret_cast<std::uintptr_t>(storage) % needed.alignment)
        return AETHER_HOST_INVALID_ARGUMENT;
    return size < needed.size ? AETHER_HOST_INSUFFICIENT_STORAGE : AETHER_HOST_OK;
}
bool overlap(void *first, std::size_t first_size, void *second, std::size_t second_size) noexcept
{
    const auto a = reinterpret_cast<std::uintptr_t>(first),
               b = reinterpret_cast<std::uintptr_t>(second);
    return a <= b ? b - a < first_size : a - b < second_size;
}
error publication_error(shared_status value) noexcept
{
    switch (value)
    {
    case shared_status::ok:
        return error::ok;
    case shared_status::invalid_argument:
        return error::invalid_argument;
    case shared_status::full:
        return error::full;
    case shared_status::empty:
        return error::empty;
    case shared_status::closed:
        return error::closed;
    case shared_status::stale_generation:
        return error::stale_generation;
    case shared_status::insufficient_capacity:
        return error::insufficient_capacity;
    default:
        return error::transport_failure;
    }
}
} // namespace
struct aether_host_listener
{
    ipc_listener native;
};
struct aether_host_connection
{
    ipc_connection native;
    aether_host_policy policy{};
    aether_host_rpc *borrower{};
    std::uint64_t rpc_generation{}, last_request_id{};
};
namespace
{
peer_policy native_policy(aether_host_connection &connection) noexcept
{
    return {&connection, [](void *context, peer_identity peer) noexcept
            {
                const auto &policy = static_cast<aether_host_connection *>(context)->policy;
                return !policy.authorize ||
                       policy.authorize(policy.context, {peer.pid, peer.uid, peer.gid}) != 0;
            }};
}
struct capture
{
    aether_host_connection *connection;
    aether_host_send_result result{unattempted()};
};
message_sender sender(capture &state) noexcept
{
    return {&state, [](void *context) noexcept
            { return static_cast<capture *>(context)->connection->native.generation(); },
            [](void *context, std::uint64_t generation, std::uint32_t contract,
               std::span<const std::uint8_t> payload) noexcept
            {
                auto &value = *static_cast<capture *>(context);
                if (generation != value.connection->native.generation())
                {
                    value.result = unattempted(AETHER_HOST_ERROR_STALE_GENERATION);
                    return error::stale_generation;
                }
                const auto published = value.connection->native.send(contract, payload);
                const auto status = publication_error(published.publication);
                value.result = {convert(status), 1, convert(published.publication),
                                convert(published.notification)};
                return status;
            }};
}
aether_host_completion completion(completion_result result) noexcept
{
    return {convert(result.status), convert(result.state), result.remote_status, result.size};
}
} // namespace
struct aether_host_rpc
{
    capture sending;
    pending_request *entries;
    std::size_t capacity, outstanding{};
    rpc_tracker tracker;
    aether_host_rpc(aether_host_connection *connection, pending_request *storage, std::size_t count,
                    std::uint64_t first) noexcept
        : sending{connection}, entries(storage), capacity(count),
          tracker(sender(sending), {storage, count}, first)
    {
    }
};
namespace
{
constexpr std::size_t pending_offset = (sizeof(aether_host_rpc) + alignof(pending_request) - 1) /
                                       alignof(pending_request) * alignof(pending_request);
}
extern "C"
{
    aether_host_requirement aether_host_listener_requirement(void)
    {
        return requirement<aether_host_listener>();
    }
    aether_host_requirement aether_host_connection_requirement(void)
    {
        return requirement<aether_host_connection>();
    }
    aether_host_requirement aether_host_rpc_requirement(size_t count)
    {
        if (count == 0 || count > AETHER_HOST_PENDING_LIMIT ||
            count > (std::numeric_limits<std::size_t>::max() - pending_offset) /
                        sizeof(pending_request))
            return {AETHER_HOST_INVALID_ARGUMENT, 0, 0};
        return {AETHER_HOST_OK, pending_offset + count * sizeof(pending_request),
                alignof(aether_host_rpc) > alignof(pending_request) ? alignof(aether_host_rpc)
                                                                    : alignof(pending_request)};
    }
    aether_host_status aether_host_listener_init(void *storage, size_t size,
                                                 aether_host_listener **output)
    {
        if (!output)
            return AETHER_HOST_INVALID_ARGUMENT;
        const auto checked = check_storage(storage, size, aether_host_listener_requirement());
        if (checked != AETHER_HOST_OK)
            return checked;
        if (overlap(storage, sizeof(aether_host_listener), output, sizeof(*output)))
            return AETHER_HOST_INVALID_ARGUMENT;
        if (*output)
            return AETHER_HOST_INVALID_STATE;
        *output = ::new (storage) aether_host_listener;
        return AETHER_HOST_OK;
    }
    aether_host_status aether_host_connection_init(void *storage, size_t size,
                                                   aether_host_connection **output)
    {
        if (!output)
            return AETHER_HOST_INVALID_ARGUMENT;
        const auto checked = check_storage(storage, size, aether_host_connection_requirement());
        if (checked != AETHER_HOST_OK)
            return checked;
        if (overlap(storage, sizeof(aether_host_connection), output, sizeof(*output)))
            return AETHER_HOST_INVALID_ARGUMENT;
        if (*output)
            return AETHER_HOST_INVALID_STATE;
        *output = ::new (storage) aether_host_connection;
        return AETHER_HOST_OK;
    }
    aether_host_status aether_host_rpc_init(void *storage, size_t size,
                                            aether_host_connection *connection, size_t count,
                                            uint64_t first, aether_host_rpc **output)
    {
        if (!output || !connection || first == 0)
            return AETHER_HOST_INVALID_ARGUMENT;
        const auto needed = aether_host_rpc_requirement(count);
        const auto checked = check_storage(storage, size, needed);
        if (checked != AETHER_HOST_OK)
            return checked;
        if (overlap(storage, needed.size, output, sizeof(*output)))
            return AETHER_HOST_INVALID_ARGUMENT;
        if (*output)
            return AETHER_HOST_INVALID_STATE;
        if (overlap(storage, needed.size, connection, sizeof(*connection)))
            return AETHER_HOST_INVALID_ARGUMENT;
        if (connection->borrower)
            return AETHER_HOST_BUSY;
        if (connection->native.state() != ipc_state::ready)
            return AETHER_HOST_INVALID_STATE;
        const auto generation = connection->native.generation();
        if (generation == connection->rpc_generation && first <= connection->last_request_id)
            return AETHER_HOST_INVALID_ARGUMENT;
        if (generation != connection->rpc_generation)
        {
            connection->rpc_generation = generation;
            connection->last_request_id = 0;
        }
        void *pending = static_cast<std::byte *>(storage) + pending_offset;
        auto *entries = ::new (pending) pending_request[count];
        *output = ::new (storage) aether_host_rpc(connection, entries, count, first);
        connection->borrower = *output;
        return AETHER_HOST_OK;
    }
    aether_host_status aether_host_listener_destroy(aether_host_listener **handle)
    {
        if (!handle)
            return AETHER_HOST_INVALID_ARGUMENT;
        if (*handle)
        {
            (*handle)->~aether_host_listener();
            *handle = nullptr;
        }
        return AETHER_HOST_OK;
    }
    aether_host_status aether_host_connection_destroy(aether_host_connection **handle)
    {
        if (!handle)
            return AETHER_HOST_INVALID_ARGUMENT;
        if (*handle)
        {
            if ((*handle)->borrower)
                return AETHER_HOST_BUSY;
            (*handle)->~aether_host_connection();
            *handle = nullptr;
        }
        return AETHER_HOST_OK;
    }
    aether_host_status aether_host_rpc_destroy(aether_host_rpc **handle)
    {
        if (!handle)
            return AETHER_HOST_INVALID_ARGUMENT;
        if (*handle)
        {
            auto *value = *handle;
            if (value->outstanding)
                return AETHER_HOST_BUSY;
            auto *entries = value->entries;
            const auto count = value->capacity;
            value->sending.connection->borrower = nullptr;
            value->~aether_host_rpc();
            for (std::size_t i = 0; i < count; ++i)
                entries[i].~pending_request();
            *handle = nullptr;
        }
        return AETHER_HOST_OK;
    }
    aether_host_status aether_host_listener_open(aether_host_listener *listener, const char *name,
                                                 size_t size)
    {
        if (!listener || !name || size == 0)
            return AETHER_HOST_INVALID_ARGUMENT;
        return convert(listener->native.open({name, size}));
    }
    aether_host_status aether_host_listener_close(aether_host_listener *listener)
    {
        if (!listener)
            return AETHER_HOST_INVALID_ARGUMENT;
        listener->native.close();
        return AETHER_HOST_OK;
    }
    int aether_host_listener_handle(const aether_host_listener *listener)
    {
        return listener ? listener->native.native_handle() : -1;
    }
    aether_host_status aether_host_listener_accept(aether_host_listener *listener,
                                                   aether_host_connection *connection,
                                                   uint32_t capacity, uint64_t generation,
                                                   aether_host_policy policy, uint64_t deadline)
    {
        if (!listener || !connection)
            return AETHER_HOST_INVALID_ARGUMENT;
        if (connection->borrower)
            return AETHER_HOST_BUSY;
        if (connection->native.state() != ipc_state::closed)
            return AETHER_HOST_INVALID_STATE;
        connection->policy = policy;
        return convert(listener->native.accept(connection->native, {capacity, generation},
                                               native_policy(*connection), deadline));
    }
    aether_host_status aether_host_connect(aether_host_connection *connection, const char *name,
                                           size_t size, uint32_t capacity,
                                           aether_host_policy policy, uint64_t deadline)
    {
        if (!connection || !name || size == 0)
            return AETHER_HOST_INVALID_ARGUMENT;
        if (connection->borrower)
            return AETHER_HOST_BUSY;
        if (connection->native.state() != ipc_state::closed)
            return AETHER_HOST_INVALID_STATE;
        connection->policy = policy;
        return convert(connection->native.start_connect({name, size}, capacity,
                                                        native_policy(*connection), deadline));
    }
    aether_host_status aether_host_progress(aether_host_connection *connection, uint64_t tick)
    {
        return connection ? convert(connection->native.progress(tick))
                          : AETHER_HOST_INVALID_ARGUMENT;
    }
    aether_host_native_view aether_host_connection_view(const aether_host_connection *connection)
    {
        if (!connection)
            return {AETHER_HOST_INVALID_ARGUMENT,
                    AETHER_HOST_CONNECTION_CLOSED,
                    -1,
                    -1,
                    0,
                    0,
                    0,
                    {0, 0, 0}};
        const auto &native = connection->native;
        const auto peer = native.peer();
        return {AETHER_HOST_OK,       convert(native.state()),       native.control_handle(),
                native.wake_handle(), native.control_events(),       native.last_errno(),
                native.generation(),  {peer.pid, peer.uid, peer.gid}};
    }
    aether_host_status aether_host_connection_close(aether_host_connection *connection)
    {
        if (!connection)
            return AETHER_HOST_INVALID_ARGUMENT;
        if (connection->borrower)
            return AETHER_HOST_BUSY;
        connection->native.close();
        return AETHER_HOST_OK;
    }
    aether_host_status aether_host_consume_wake(aether_host_connection *connection)
    {
        return connection ? convert(connection->native.consume_wake())
                          : AETHER_HOST_INVALID_ARGUMENT;
    }
    aether_host_status aether_host_notify_peer(aether_host_connection *connection)
    {
        return connection ? convert(connection->native.notify_peer())
                          : AETHER_HOST_INVALID_ARGUMENT;
    }
    aether_host_send_result aether_host_send(aether_host_connection *connection,
                                             uint64_t generation, uint32_t contract,
                                             const uint8_t *bytes, size_t size)
    {
        if (!connection || !bytes_valid(bytes, size))
            return unattempted();
        capture state{connection};
        const auto status = sender(state).send(generation, contract, {bytes, size});
        state.result.error = convert(status);
        return state.result;
    }
    aether_host_receive_result aether_host_receive(aether_host_connection *connection,
                                                   uint8_t *bytes, size_t capacity)
    {
        if (!connection || !bytes_valid(bytes, capacity))
            return {AETHER_HOST_PUB_INVALID_ARGUMENT, 0, 0};
        const auto received = connection->native.receive({bytes, capacity});
        return {convert(received.status), received.contract_id, received.size};
    }
    aether_host_send_result aether_host_shutdown_send(aether_host_connection *connection)
    {
        if (!connection)
            return unattempted();
        const auto result = connection->native.shutdown_send();
        return {convert(publication_error(result.publication)), 1, convert(result.publication),
                convert(result.notification)};
    }
    aether_host_submission aether_host_rpc_submit(aether_host_rpc *rpc, uint32_t contract,
                                                  const uint8_t *bytes, size_t size, int enabled,
                                                  uint64_t deadline)
    {
        if (!rpc || !bytes_valid(bytes, size) || (enabled != 0 && enabled != 1))
            return {AETHER_HOST_RPC_INVALID_ARGUMENT, {0, 0}, unattempted()};
        rpc->sending.result = unattempted(AETHER_HOST_ERROR_OK);
        const auto result = rpc->tracker.submit(contract, {bytes, size}, {enabled != 0, deadline});
        if (result.status == rpc_status::ok)
        {
            ++rpc->outstanding;
            rpc->sending.connection->last_request_id = result.key.id;
        }
        rpc->sending.result.error = convert(result.transport_status);
        return {
            convert(result.status), {result.key.generation, result.key.id}, rpc->sending.result};
    }
    aether_host_rpc_status aether_host_rpc_cancel(aether_host_rpc *rpc, aether_host_key key)
    {
        return rpc ? convert(rpc->tracker.cancel({key.generation, key.id}))
                   : AETHER_HOST_RPC_INVALID_ARGUMENT;
    }
    aether_host_rpc_status aether_host_rpc_expire(aether_host_rpc *rpc, uint64_t tick)
    {
        return rpc ? convert(rpc->tracker.expire(tick)) : AETHER_HOST_RPC_INVALID_ARGUMENT;
    }
    aether_host_rpc_status aether_host_rpc_accept(aether_host_rpc *rpc, uint32_t contract,
                                                  const uint8_t *bytes, size_t size)
    {
        return rpc && bytes_valid(bytes, size)
                   ? convert(rpc->tracker.accept_response(contract, {bytes, size}))
                   : AETHER_HOST_RPC_INVALID_ARGUMENT;
    }
    aether_host_rpc_status aether_host_rpc_accept_decoded(aether_host_rpc *rpc, aether_host_key key,
                                                          uint32_t contract, uint32_t status,
                                                          const uint8_t *bytes, size_t size)
    {
        return rpc && bytes_valid(bytes, size)
                   ? convert(rpc->tracker.accept_response({key.generation, key.id}, contract,
                                                          status, {bytes, size}))
                   : AETHER_HOST_RPC_INVALID_ARGUMENT;
    }
    aether_host_completion aether_host_rpc_poll(const aether_host_rpc *rpc, aether_host_key key)
    {
        return rpc ? completion(rpc->tracker.poll({key.generation, key.id}))
                   : aether_host_completion{AETHER_HOST_RPC_INVALID_ARGUMENT,
                                            AETHER_HOST_RPC_VACANT, 0, 0};
    }
    aether_host_completion aether_host_rpc_collect(aether_host_rpc *rpc, aether_host_key key,
                                                   uint8_t *bytes, size_t capacity)
    {
        if (!rpc || !bytes_valid(bytes, capacity))
            return {AETHER_HOST_RPC_INVALID_ARGUMENT, AETHER_HOST_RPC_VACANT, 0, 0};
        const auto result = rpc->tracker.take({key.generation, key.id}, {bytes, capacity});
        if (result.status == rpc_status::ok)
            --rpc->outstanding;
        return completion(result);
    }
    aether_host_rpc_status aether_host_rpc_shutdown(aether_host_rpc *rpc)
    {
        if (!rpc)
            return AETHER_HOST_RPC_INVALID_ARGUMENT;
        rpc->tracker.shutdown();
        return AETHER_HOST_RPC_OK;
    }
    aether_host_rpc_status aether_host_rpc_transport_failed(aether_host_rpc *rpc)
    {
        if (!rpc)
            return AETHER_HOST_RPC_INVALID_ARGUMENT;
        rpc->tracker.transport_failed();
        return AETHER_HOST_RPC_OK;
    }
    size_t aether_host_rpc_outstanding(const aether_host_rpc *rpc)
    {
        return rpc ? rpc->outstanding : 0;
    }
    aether_host_request aether_host_decode_request(const uint8_t *bytes, size_t size)
    {
        if (!bytes_valid(bytes, size))
            return {AETHER_HOST_RPC_INVALID_ARGUMENT, {0, 0}, nullptr, 0};
        const auto decoded = decode_request({bytes, size});
        if (decoded.status != rpc_status::ok)
            return {convert(decoded.status), {0, 0}, nullptr, 0};
        return {AETHER_HOST_RPC_OK,
                {decoded.key.generation, decoded.key.id},
                decoded.payload.data(),
                decoded.payload.size()};
    }
    aether_host_send_result aether_host_respond(aether_host_connection *connection,
                                                uint64_t generation, uint32_t contract,
                                                aether_host_key key, uint32_t remote,
                                                const uint8_t *bytes, size_t size)
    {
        if (!connection || !bytes_valid(bytes, size))
            return unattempted();
        capture state{connection};
        const auto status = send_response(sender(state), generation, contract,
                                          {key.generation, key.id}, remote, {bytes, size});
        state.result.error = convert(status);
        return state.result;
    }
}
