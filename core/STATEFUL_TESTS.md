# Stateful channel, RPC and ownership checks

`aether_model_tests` runs 800,000 deterministic transitions across four recorded
seeds: 1, 20261210, 0x9e3779b97f4a7c15 and 0xffffffffffffffff. A failed check prints
seed, transition and source line. Every operation uses public APIs; production
storage and private counters are not mutated by the test.

Channel cases use capacities one and seven. A shifting reference FIFO checks
ordering and bytes across send, receive, undersized-output rejection, close,
drain, reopen and stale generations. Sentinel outputs verify that failures and
unused output suffixes stay untouched. Reference state is checked after each
operation; it does not share production ring indices.

The RPC model retains five independent expected lifecycle records while randomly
interleaving submission, response, repeated/late response, cancellation, monotonic
expiry, regressed-clock rejection and terminal collection with short outputs.
Responses are selected independently of submission order. Every live entry is
checked after each transition, including retention until collection and immediate
unknown-request rejection afterward. Final transport failure followed by shutdown
must preserve prior terminal outcomes. Outgoing requests are decoded and checked
through the real channel but drained immediately; transport backpressure and
connection recovery remain covered by their separate fixtures.

The ownership model randomly registers/reuses three resources and eight lease
slots, borrows subranges, releases producer/lease references in varied orders,
transfers exclusive ownership and injects reclaim failures followed by retries.
A separate reference graph computes resource, producer, lease and pending-reclaim
counts after each operation. Successful reclaim callbacks must exactly account
for all retired resources, and stale lease/producer handles must reject. The
model assumes platform authorization and quiescence; permission denial and killed
borrower retirement are exercised by directed and real-process fixtures.

Linux GCC11.4 Release passed the full 12-test core/protocol suite with linked
allocation interception, including this model. Clang20 ASan/UBSan/LSan passed the
model outside ptrace. These finite checks supplement directed tests and continuous
campaigns. They are not an exhaustive proof, a concurrent model checker, a full
64-bit generation rollover run, or an eight-hour result.
