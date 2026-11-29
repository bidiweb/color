# `rest_chat` Documentation

- **[spec.md](spec.md)** — problem statement, motivation for stateless HTTP request/response communication, and the communication properties `rest_chat` guarantees.
- **[protocol.md](protocol.md)** — normative HTTP wire protocol specification, client/server state machines, worked HTTP examples, and safety/liveness proofs.
- **[failover.md](failover.md)** — server failover specification: periodic checkpointing and the `503`/replay recovery protocol.

For an overview and quickstart, see [../README.md](../README.md).
For the verification harness and checked invariants, see [../verification/README.md](../verification/README.md).
