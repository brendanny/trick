# Simulation state access

Use `Trick::StateAccess` inside the job that owns the data. Give a service
worker a `Trick::StateRequests&` from `trick_mm.state.requests()`. A worker
can submit a read or write and poll its receipt. Only the scheduler applies
queued operations to live values.

## Ownership and lifetime

| Component | Responsibility |
| --- | --- |
| Kernel `StateRegistry` | Owns one set of registration records, address and name indexes, and binding generations. The compatibility Memory Manager houses the registry for the run. |
| Model or legacy allocator | Owns the storage. The manager releases local allocations. An external owner unregisters borrowed storage before moving or destroying it. |
| Kernel `StateAccess` | Checks a path against the schema, validates access permissions and copies a scalar under the binding lock. |
| `StateService` | Owns the queue, pending requests and publication of results. The default assembly schedules its jobs. |
| `LegacyStateAccess` | Resolves existing Variable Server `var_exists` and `var_set` calls on the calling thread. Handles legacy references and assignment cleanup. |

The address index includes anonymous allocations. A named root is a starting
object, such as `dyn` in `dyn.cannon.pos[1]`. Embedded members share the
root's lifetime. The kernel prepares a path using the type descriptors
without reading the model. The resulting operation contains a run identity,
root name, generation, checked offset, scalar type and any input value.
A successful resize, rename, removal and re-registration, reset or checkpoint
restore invalidates earlier operations for the affected roots. Checkpoint
ordering IDs are independent of these generations.

The registry lock protects registration and lifetime during a copy. Model
jobs normally write their fields directly. The scheduler or application
must separately ensure exclusive access. A worker must stop using the
submission interface before its service is destroyed. Completed receipts
can outlive the simulation.

## In-frame access

An executing job can use the kernel directly. Reuse a prepared operation
for repeated reads without parsing a path on each frame.

```cpp
Trick::StateAccess access(trick_mm.mm);
auto position = access.prepare_read("dyn.cannon.pos[1]");

// In the owning job
auto sample = access.apply(position);
if (sample.status == Trick::StateStatus::ok)
{
    consume_position(sample.value);
}
```

For one-off access, use `access.read(path)` or `access.write(path, value)`.
Check the status before consuming a result. Prepare a fresh operation
after a stale result only if the caller intends to target the new binding.

## Service requests

```cpp
auto& input = trick_mm.state.requests();
auto write = input.write("dyn.cannon.vel[0]", 12.5);
auto read = input.read("dyn.cannon.vel[0]");

// Poll later. Never spin waiting for a boundary in a simulation job.
auto result = read.poll();
if (result.status == Trick::StateStatus::ok)
{
    publish(result.tick, result.sequence, result.value);
}
```

A Python input or Variable Server command can retain the same receipts.

```python
requests = trick_mm.state.requests()
write = requests.write("dyn.cannon.vel[0]", 12.5)
read = requests.read("dyn.cannon.vel[0]")

# In a later callback
result = read.poll()
if result.status == trick.StateStatus_ok:
    print(result.tick, result.sequence, result.value)
```

Submission validates metadata and creates an owned ticket. It never waits
for a simulation frame. Both writes and reads are processed in queue order.
A read after a successful write in the same batch observes the new value
unless another operation intervenes. Check each receipt independently.
A batch has no rollback. Socket I/O, encoding and formatting belong to the
worker after publication.

| Default job | Action |
| --- | --- |
| Initialization, phase 65533 | Consume input queued before the first frame, before the default assembly starts child threads. The Executive can skip initialization when restarting. |
| End of frame, phase 1 | Process a batch after phase 0 checkpoint loads and before later end-of-frame jobs. |
| Freeze, phase 1 | Process another batch while simulation time is stopped. A sequence number distinguishes boundaries at the same tick. |
| Shutdown, phase 1 | Close submission and complete outstanding tickets as `closed`. Destruction also closes the queue. |

Scheduled children finish before simulation time advances. Async and
asynchronous must-finish children can overlap either frame boundary.
The default service returns `busy` for the entire frame or freeze batch
when either kind is configured. It cannot detect unscheduled writers,
including other libraries and concurrent legacy Variable Server operations.
Keep those away from fields covered by this service. A custom scheduler
calling `synchronize` must establish the same exclusion.

The default capacity is 128 pending requests. A full queue returns
`queue_full`. If a producer holds the queue lock, the scheduler leaves
the batch pending until a later boundary. If it cannot acquire the registry
lock for an individual operation, that operation completes as `busy`
without touching the field. No failed write is retried automatically.
Responses consumed at a boundary include the actual simulation tick,
phase and sequence. Submission errors and cancellations have phase `none`.
The two batch vectors are reserved at construction. Ticket and string
lifetimes can still involve heap operations. This path has no hard
real-time guarantee.

## Supported fields and compatibility

- The new API accepts named roots, nested members and fully indexed
  fixed arrays with decimal indices. Paths are limited to 512 bytes.
  Supported leaves are `double`, `float`, `int`, `unsigned int` and `bool`.
  Values use `double` in the field's declared units. Writes require finite,
  in-range inputs and reject fractional integers. Boolean writes accept
  zero or one. Reads require variable output and writes require variable
  input at each member. Checkpoint permissions remain independent.
- Pointers, references, static members, strings, STL containers, bitfields,
  aggregates and partially indexed arrays are outside this scalar API.
  No operation retains a model pointer. The classic checkpoint agent,
  data recording, real-time injector and existing Variable Server copy
  modes still use the legacy interfaces. Existing `var_set` calls remain
  immediate, including unit conversions, and return 3 on assignment failure.
- A second registration at an occupied base address fails. Use
  `set_name_at` to name an existing allocation. Generated placement
  construction bypasses per-class allocation hooks so one array produces
  one record. Resizing an allocation with a compiler array cookie is
  rejected because the legacy resize cannot recreate it.
- Rebuild Trick and regenerate simulation code together. The C descriptor
  layout is unchanged. The C++ object layout changed, and the Python
  bindings prevent replacement of the manager and service objects.
  Define `TRICK_NO_STATE_SERVICE` before including the default system
  objects to omit the queue and its jobs. A custom Memory Manager
  simulation object can construct its own service after the manager.
