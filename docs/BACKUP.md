# Cloud backup

The app can keep an encrypted copy of messages and saved media in S3-compatible storage that the user owns. The code is
in `src/core/backup/`; the pages are `src/qml/settings/SettingsCloudBackup*.qml`.

## What is stored

Everything lives under `<prefix>/<account>/`, where `<account>` is a hash of the account ID.

| Object | Content |
| --- | --- |
| `key` | The master key, wrapped once with the passphrase and once with the recovery key |
| `d/<machine>/manifest` | The objects this computer relies on. Written last in every run |
| `d/<machine>/<random name>` | One month of messages, shared tables, or the list of media this computer relies on |
| `b/<2 hex>/<64 hex>` | One media file, shared by all computers of the account |

Each computer writes only to its own directory, plus `b/`. A restore merges the backups of all computers and never
replaces messages that are already there.

Hidden chats are not uploaded, and hiding a chat later removes it from the backup. Self-destructing messages are
uploaded without their media and leave the backup once their time is up.

## Encryption

Files are compressed with zstd and sealed with libsodium's `crypto_secretstream_xchacha20poly1305`. The object's name
and format version are authenticated, so a file that was changed, cut short or renamed is refused. The passphrase goes
through Argon2id (256 MiB, 3 passes). The provider still sees the number, size and time of the objects.

The master key is kept in the system keyring. Without a keyring the app asks for the secret key and the passphrase at
each start and writes neither to disk.

Losing both the passphrase and the recovery key means losing the backup. Changing the passphrase does not shut out
someone who kept an old copy of `key` and knows the old passphrase.

## When it runs

A run starts 5 minutes after the last change and at most 30 minutes after the first one. A recall or a deletion starts
one after about a minute. Messages go first; media follows, about one minute per run.

A run that would replace a month with less than half of its messages stops and asks, unless recalls and deletions
explain the difference.

## What removes data from the storage

| Event | Messages | Media |
| --- | --- | --- |
| Recall, delete for me, self-destruct time reached | Removed in the next run | Removed when no other message and no other computer needs the file |
| Chat deleted | The app asks first | Follows the answer |
| Sign out, change account, clear the cache or saved media | Kept | Kept |

Media is deleted only after the lists of all other computers were read. If one cannot be read, nothing is deleted.

## Saved media that gets smaller

Saved photos are rewritten without losing a pixel, equal files share their space on disk, and saved videos can be
re-encoded to H.265 (off by default). None of this changes what is already in the storage: a file is known by the hash
of its link, so it is not uploaded again. While backup is on, a video is re-encoded only after its original was
uploaded, so the storage keeps the better copy. Photos and videos of any size can be restored over a smaller one.

## Known limits

- With bucket versioning on, the provider keeps old copies, including recalled messages. The app warns about it.
- A computer that is no longer used keeps its directory. Messages recalled later stay in it, and so does the media it
  lists. The user has to delete that directory in the storage console.
- "Delete data in storage" removes only what this computer uploaded, not `key` or other computers' data.
- A recall that was sent but not confirmed by the server before signing out can stay in the backup.
- Files over 1 GiB are skipped and counted in Settings.
- Uploading needs libcurl 7.87 or newer.
- Turning backup on for 500,000 messages blocks the window once for about a quarter of a second (debug build).

## Tests

`test_seal`, `test_backup_*`, `test_s3_*` and `test_system_cloud_backup` use synthetic data and loopback servers. The
cases against MinIO are skipped until `scripts/ci/fetch-minio.sh` has fetched the server or `ZALOS_MINIO` points to it.

`ZALOS_BACKUP_MEASURE=500000 ./test_backup_engine longestMainThreadStall` prints the longest time the window was blocked.
