// SPDX-License-Identifier: MIT
#include "telemetry_core.hpp"

#include <cstdio>
#include <cstdlib>
namespace api = aether::generated::telemetry;
namespace core = aether::core;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "bounded event check failed at %d\n", line);
        std::exit(1);
    }
}
#define CHECK(x) check((x), __LINE__)

void codecs()
{
    api::batch value{};
    std::uint8_t bytes[16]{};
    auto encoded = api::encode_batch(value, bytes);
    CHECK(encoded.status == api::codec_status::ok && encoded.size == 2);
    value.samples.size = 1;
    value.samples.values[0] = 0x1234;
    encoded = api::encode_batch(value, bytes);
    CHECK(encoded.size == 4 && bytes[0] == 1 && bytes[1] == 0 && bytes[2] == 0x34 &&
          bytes[3] == 0x12);
    api::batch copy{};
    CHECK(api::decode_batch({bytes, 4}, copy) == api::codec_status::ok);
    CHECK(copy.samples.size == 1 && copy.samples.values[0] == 0x1234);
    CHECK(api::decode_batch({bytes, 5}, copy) == api::codec_status::malformed);
    bytes[0] = 3;
    CHECK(api::decode_batch({bytes, 4}, copy) == api::codec_status::malformed);
    CHECK(copy.samples.size == 1);
    bytes[0] = 4;
    CHECK(api::decode_batch({bytes, 4}, copy) == api::codec_status::invalid_value);
    CHECK(copy.samples.values[0] == 0x1234);
    value.samples.size = 4;
    bytes[0] = 99;
    CHECK(api::encode_batch(value, bytes).status == api::codec_status::invalid_value &&
          bytes[0] == 99);
    value.samples.size = 3;
    value.samples.values[2] = 77;
    CHECK(api::encode_batch(value, bytes).size == 8);
    CHECK(api::decode_batch({bytes, 8}, copy) == api::codec_status::ok &&
          copy.samples.values[2] == 77);
    CHECK(api::encode_batch(value, {bytes, 7}).status == api::codec_status::insufficient_capacity);
    api::variable_nested variable{};
    variable.batches.size = 1;
    variable.batches.values[0] = value;
    CHECK(api::encode_variable_nested(variable, bytes).size == 10);
    api::variable_nested variable_copy{};
    CHECK(api::decode_variable_nested({bytes, 10}, variable_copy) == api::codec_status::ok);
    CHECK(variable_copy.batches.size == 1 &&
          variable_copy.batches.values[0].samples.values[2] == 77);
    api::nested nested{};
    nested.batches[1] = value;
    CHECK(api::encode_nested(nested, bytes).size == 10);
    api::nested nested_copy{};
    CHECK(api::decode_nested({bytes, 10}, nested_copy) == api::codec_status::ok);
    CHECK(nested_copy.batches[0].samples.size == 0 &&
          nested_copy.batches[1].samples.values[2] == 77);
}

void rpc_and_notifications()
{
    core::message_slot slots[1];
    core::channel queue(slots);
    core::pending_request entries[1];
    core::rpc_tracker tracker(queue, entries);
    api::client client(tracker);
    api::exchange_request request{};
    request.value.samples.size = 1;
    request.value.samples.values[0] = 42;
    auto submitted = client.submit_exchange(request);
    CHECK(submitted.operation.status == core::rpc_status::ok);
    std::uint8_t bytes[64]{};
    auto received = queue.receive(1, bytes);
    CHECK(received.status == core::error::ok && received.size == 26);
    api::exchange_request decoded{};
    api::exchange_ticket ticket{};
    CHECK(api::server::decode_exchange(received.contract_id, {bytes, received.size}, decoded,
                                       ticket) == api::codec_status::ok);
    CHECK(decoded.value.samples.size == 1 && decoded.value.samples.values[0] == 42);
    CHECK(api::server::respond_exchange(core::as_sender(queue), 1, ticket, 0, {}).transport ==
          core::error::ok);
    received = queue.receive(1, bytes);
    CHECK(received.size == 28);
    CHECK(client.accept_response(received.contract_id, {bytes, received.size}) ==
          core::rpc_status::ok);
    api::exchange_response output{};
    output.result.samples.size = 3;
    CHECK(client.collect_exchange(submitted.ticket, output).codec == api::codec_status::ok);
    CHECK(output.result.samples.size == 0);

    api::ready_notification notification{request.value};
    CHECK(api::notifications::send_ready(core::as_sender(queue), 1, notification).transport ==
          core::error::ok);
    CHECK(api::notifications::send_ready(core::as_sender(queue), 1, notification).transport ==
          core::error::full);
    received = queue.receive(1, bytes);
    CHECK(received.contract_id == 100 && received.size == 10);
    api::ready_notification event{};
    CHECK(api::notifications::decode_ready(200, {bytes, received.size}, event) ==
          api::codec_status::route_mismatch);
    CHECK(api::notifications::decode_ready(100, {bytes, received.size}, event) ==
          api::codec_status::ok);
    CHECK(event.value.samples.values[0] == 42);
    bytes[0] = 4;
    CHECK(api::notifications::decode_ready(100, {bytes, received.size}, event) ==
          api::codec_status::version_mismatch);
    CHECK(event.value.samples.values[0] == 42);
}

struct platform
{
    unsigned reclaimed{};
};
core::ownership_status authorize(void*, std::uint64_t caller, std::uint64_t owner,
                                 std::uint64_t borrower, core::buffer_descriptor,
                                 core::ownership_operation operation) noexcept
{
    const bool allowed =
        owner == 1 && (operation == core::ownership_operation::release_lease ? caller == borrower
                                                                             : caller == owner);
    return allowed ? core::ownership_status::ok : core::ownership_status::permission_denied;
}
core::ownership_status reclaim(void* context, core::buffer_descriptor) noexcept
{
    ++static_cast<platform*>(context)->reclaimed;
    return core::ownership_status::ok;
}
void topics()
{
    platform context{};
    core::resource_entry resources[1];
    core::lease_entry leases[4];
    core::ownership_ledger ledger(resources, leases, {&context, authorize, reclaim});
    core::subscription_entry subscriptions[2];
    core::publisher publisher(ledger, subscriptions);
    core::message_slot first_slots[1], second_slots[1];
    core::channel first(first_slots), second(second_slots);
    auto fast = api::data_topic::subscribe(publisher, 2, first);
    auto slow = api::data_topic::subscribe(publisher, 3, second);
    CHECK(fast.status == core::publication_status::ok &&
          slow.status == core::publication_status::ok);
    std::uint8_t mapped[14]{};
    api::data_event event{};
    event.value.samples.size = 1;
    event.value.samples.values[0] = 99;
    const auto encoded = api::encode_data_event(event, mapped);
    CHECK(encoded.status == api::codec_status::ok && encoded.size == 10);
    auto resource = ledger.register_resource(1, 1, encoded.size);
    CHECK(resource.status == core::ownership_status::ok);
    core::subscriber_delivery results[2];
    auto invalid = resource.descriptor;
    invalid.length = 1;
    CHECK(api::data_topic::publish(publisher, 1, invalid, results).status ==
          core::publication_status::invalid_argument);
    CHECK(ledger.counts().leases == 0);
    CHECK(api::data_topic::publish(publisher, 1, resource.descriptor, {results, 1}).status !=
          core::publication_status::ok);
    CHECK(ledger.counts().leases == 0);
    CHECK(api::data_topic::publish(publisher, 1, resource.descriptor, results).delivered == 2);
    const auto held = api::data_topic::receive(publisher, fast.subscription);
    CHECK(held.status == core::publication_status::ok);
    api::data_event decoded{};
    CHECK(api::data_topic::decode({mapped, encoded.size}, decoded) == api::codec_status::ok);
    CHECK(decoded.value.samples.values[0] == 99);
    const auto partial = api::data_topic::publish(publisher, 1, resource.descriptor, results);
    CHECK(partial.delivered == 1 && partial.rejected == 1 && ledger.counts().leases == 3);
    CHECK(ledger.release_producer(1, resource.descriptor) == core::ownership_status::ok);
    CHECK(api::data_topic::unsubscribe(publisher, 2, fast.subscription).leases_released == 1);
    CHECK(api::data_topic::unsubscribe(publisher, 3, slow.subscription).leases_released == 1);
    CHECK(ledger.counts().leases == 1 && context.reclaimed == 0);
    mapped[0] = 4;
    CHECK(api::data_topic::decode({mapped, encoded.size}, decoded) ==
          api::codec_status::version_mismatch);
    CHECK(ledger.counts().leases == 1); // Decode does not retire consumer ownership.
    CHECK(ledger.release_lease(2, held.lease) == core::ownership_status::ok);
    CHECK(ledger.counts().resources == 0 && ledger.counts().leases == 0 && context.reclaimed == 1);
}
int main()
{
    codecs();
    rpc_and_notifications();
    topics();
    std::puts("bounded events passed");
}
