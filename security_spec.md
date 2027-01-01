# Security Specification — Aether-x86 Studio (Firebase)

## Phase 0: Data Invariants

1. **Zero PII in public collections**: `/ota_releases`, `/games_catalog`, `/mp_rooms`, and `/mp_rooms/{roomCode}/messages` never store email addresses, phone numbers, or addresses.
2. **Admin RBAC integrity**: Only verified users (`email_verified == true`) present in `/admins/{uid}` or matching the bootstrapped admin email (`minhacontaparausar0@gmail.com` with `email_verified == true`) can create, edit, or delete `/ota_releases` and `/games_catalog` entries. No user can write to `/admins/{uid}`.
3. **Immutable provenance & timestamps**: `createdAt`, `publishedBy`, `ownerUid`, `seat1Uid`, `code`, and `userId` are immutable after creation. All `createdAt`, `updatedAt`, and `downloadedAt` fields must equal `request.time`.
4. **Tiered updates on Games Catalog**: Verified non-admin users can ONLY increment `downloadsCount` by strictly `+1` alongside `updatedAt == request.time`.
5. **Multiplayer Room Integrity**:
   - Room IDs (`roomCode`) must match `^[A-Z0-9]{4,6}$` and equal `data.code`.
   - `board` is strictly bounded (size `9` for `tictactoe`, `42` for `connect4`).
   - Only the player whose `uid` matches the current `turn` seat may apply a `move` action, and only while `status == 'playing'`.
   - Once `status == 'finished'`, moves are blocked (terminal state lock); only a participant may initiate `rematch` (or an admin may override).
   - Chat messages in `/mp_rooms/{roomCode}/messages/{msgId}` require the parent room to exist and `request.auth.uid` to be `seat1Uid` or `seat2Uid` (Master Gate).
6. **Private Library Isolation**: `/users/{userId}/library/{gameId}` is readable and writable exclusively by `userId` (or admin).
7. **List Query Enforcement**: Every `allow list` rule evaluates `resource.data` (or bound parent wildcard for private owner library / room participants). Public catalogs require `resource.data.isPublic == true`.

## The "Dirty Dozen" Attack Payloads (All Must Return `PERMISSION_DENIED`)

1. **Unverified Admin Email Spoof**: `{ auth: { uid: "u1", token: { email: "minhacontaparausar0@gmail.com", email_verified: false } } }` writing `/ota_releases/v9-9-9`.
2. **Self-Assigned Admin Record**: Verified user writes `/admins/u1` with `{ uid: "u1", createdAt: request.time }`.
3. **Shadow Field Injection (Ghost Field)**: Admin creates `/ota_releases/v3-15-0` containing extra field `isRoot: true`.
4. **Non-Admin OTA Tampering**: Regular verified user attempts `update` or `delete` on `/ota_releases/v3-14-0-b420`.
5. **Catalog Download Counter Abuse**: Regular verified user updates `/games_catalog/doom-aex` setting `downloadsCount` to `old + 100` (instead of `old + 1`) or altering `downloadUrl`.
6. **Path Variable Poisoning**: User tries to create `/mp_rooms/THIS_ROOM_ID_IS_WAY_TOO_LONG_AND_INVALID`.
7. **Client Timestamp Forgery**: User creates `/mp_rooms/ABCD` with `createdAt` set to a past timestamp instead of `request.time`.
8. **Identity Spoofing on Room Creation**: User `u1` creates `/mp_rooms/ABCD` with `seat1Uid: "u2"` or `ownerUid: "u2"`.
9. **Out-of-Turn Move / Terminal State Bypass**: Seat 2 tries to send `move` when `turn == 1`, or either seat tries to send `move` when `status == 'finished'`.
10. **Board Size Poisoning (Value Poisoning)**: Player updates `/mp_rooms/ABCD` with a 500-element `board` array or non-integer element `board: ["hack"]`.
11. **Unauthorized Chat Eavesdropping / Injection (Master Gate)**: Non-participant `u3` attempts to read or create `/mp_rooms/ABCD/messages/m1`.
12. **Cross-User Private Library Access**: User `u2` attempts to `get`, `list`, or `create` `/users/u1/library/doom-aex`.
