# Bluetooth v3

The [public fixtures](fixtures/wire.json) are the shared byte examples for
C++, Java and Swift. The folder name v2.1 identifies a product release.
The frame version is 3. The QR prefix remains `D5V2.`.

## Transport

| Characteristic | UUID | Direction |
| --- | --- | --- |
| Service | `92021860-b1b9-4554-90bd-579882a31220` | Discovery |
| Input | `92021861-b1b9-4554-90bd-579882a31220` | Acknowledged writes |
| Output | `92021862-b1b9-4554-90bd-579882a31220` | Indications |

Subscribe before sending. The first three-byte frame contains sequence zero
and a limit from 20 through 244 bytes. Subsequent frames start with a
two-byte sequence number, starting at one in each direction. The controller
serializes indications and processes a single request over each authenticated
TLS 1.2 connection. Public-key IDs are SHA-256 of canonical P-256 SPKI.
A request QR contains the prefix and unpadded base64url of the 32-byte gate
ID followed by the phone certificate. It contains no private key.

The phone verifies the gate using its local issuer, server name and pinned
public key. The gate matches the exact approved phone leaf, checks possession
through mutual TLS and ties the session to the current grant generation.
The registry is authoritative. A locally staged Owner is eligible to complete
selection through an authenticated status request within 120 seconds.

## Binary requests and replies

All integers are big-endian. Both directions start with a two-byte count
of the bytes that follow, version, operation, 16-byte request ID and a
four-byte revision. A request then has a 32-byte gate ID followed by the
operation payload. A reply instead has one byte each for result, role and
flags, an eight-byte movement token, then any payload. The maximum sizes
including the length prefix are 900 bytes for requests and 482 for replies.

| Operation | Request payload | Result on success |
| --- | --- | --- |
| 1 Status | Empty | Current role and access, or completion of a staged selection |
| 2 List | Two-byte cursor | Next cursor, row count and up to four rows |
| 3 Grant | Two-byte DER length, DER, label and unit | 32-byte phone ID |
| 4 Delete | Phone ID | Updated revision |
| 5 PED | Eight-byte token | Next token if accepted |
| 6 Set enabled | Phone ID and boolean byte | Current or updated revision |
| 7 Set legacy | Boolean byte | Capability-dependent shared-access state |

List rows contain a 32-byte ID, enabled byte, four-byte generation, label
and unit. A cursor of 65535 marks the end. Read additional pages at the
same revision. Label and unit use one-byte lengths and at most 48 and 24
UTF-8 bytes respectively. Public phone certificates have a 768-byte limit.

| Field | Values in wire order |
| --- | --- |
| Result, 0 through 8 | Ok, Denied, Stale, Invalid, Full, Revoked, Busy, Storage, Conflict |
| Role, 0 through 3 | None, Tenant, Owner, Disabled |
| Flags | Bit 0 means shared access active. Bit 1 means the Owner can change it. |

PED tokens combine a grant generation and a counter. The controller saves
the reservation before attempting the pulse. A Busy response can follow a
consumed reservation. Do not automatically retry an uncertain action.
The optional legacy feature remains conditional on the firmware profile
and its saved configuration. Standard certificate builds do not activate it.
