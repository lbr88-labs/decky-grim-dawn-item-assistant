# External Pet Cabalist proposals

`PolicyEngine` takes a closed evidence bundle containing typed inventory,
equipment and character data, a complete stored-copy catalog, favorites, and
per-instance external metadata bound to both opaque item ID and fingerprint.
This bundle currently comes only from test fixtures. There is no qualified live
evidence provider; the plugin endpoint returns `not_ready` and the UI explains
the unavailable guidance. No hook, relay or game code contains classification.

Every proposal includes a classification, machine-readable reasons, exact item
identity/location/stack, and a hash of the policy used. `actionable` is always
false. This task creates no authorization, confirmation or vendor operation.

Hard protections include quest/bound/equipped/locked/favorite items, unknown
flags and descriptors, special item types and rarities, set/MI/double-rare/
ascendant/pet metadata, attached components/augments, relevant masteries and
skills, every conversion, named exceptions, and future targets. Unsupported
stat keys and incomplete metadata are protected. Hard named exceptions and the
two Cabalist masteries cannot be removed through configuration.

Distinct rolls are always kept. A `sell-candidate` requires a complete,
unprotected exact-fingerprint duplicate with matching descriptors. A known
stored copy protects the inventory copy from being the last copy; within bags
the smallest opaque UUID is retained. Conflicting fingerprints or duplicate
identities protect the whole ambiguous batch. This intentionally preserves
more than a best-copy scoring policy would.

`upgrade` is only a configured-stat score suggestion against complete equipped
items of the same broad type, never a claim of overall build improvement.
`other-build` retains unrelated mastery or skill modifiers. The starter policy
weights only armor; other stats are protected until explicitly modeled. Rich
build ranking and real game record metadata remain future qualifications.

The engine reads and validates `policy/pet-cabalist.json` on each proposal.
Atomic replacement of that file applies on the next request without replacing
the engine, hook or game process. Invalid configuration fails the request
closed. It can add named/future targets, relevant skills/masteries and positive
stat weights. Never use fixtures or a stale stored catalog as live evidence.
The future provider must bind fresh snapshots to a consistent negotiated
session/character/generation before exposing this endpoint.
