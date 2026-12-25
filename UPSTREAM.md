# Upstream

This is a hardfork of [Zalos](https://github.com/cpfriend1721994/zalos). No changes are sent back.

| | |
| --- | --- |
| Base tag | `v1.7.1` |
| Base commit | `0e990006` |
| Last reviewed | `060aa347` (2026-12-25) |

## Weekly review

Set aside one fixed session a week. Skipping a few weeks can leave the app unable to sign in.

1. Read the new Zalos commits in the protocol core:

   ```bash
   git fetch upstream
   git log --oneline <last-reviewed>..upstream/main -- \
     'src/core/network/zalo_session*' 'src/core/network/zalo_api_client*' \
     'src/core/network/zalo_crypto*' 'src/core/network/realtime_socket*' \
     'src/core/network/ws_*' src/core/crypto src/core/sync
   ```

2. Read the new commits of [zca-js](https://github.com/RFS-ADRENO/zca-js), above all sign-in and the listener.
3. A fix that only touches the core: `git cherry-pick -x`. A fix mixed with `ZaloClient` or QML: read it, write it
   again, and put the original commit hash in the commit message.
4. Run the tests, try it on a secondary account, then update "Last reviewed" above.

New Zalos features are not taken by default. Open an issue for each one that is wanted.

## Review log

### 2026-12-25, up to `060aa347` (1.7.2)

Taken: every fix listed for 1.7.2, translating captions and link messages (`d4c6e929`, the next change builds on it) and
building only the visible parts of a message row (`7ba62086`).

Not taken:

| Commits | Why |
| --- | --- |
| `22bcd662` `74ac9e6d` `5560a012` `2116ed4e` `1a276cf6` `b458a3c4` `44280bd2` `0a9cb9c0` `b159b948` `104e1f3d` | Code moved around. The signal split in `74ac9e6d` that stops the chat list from jumping was written again here. |
| `a7c02e8f` | Backup and restore off the window thread. Useful, but it rewrites the offline store; worth its own session. |
| `052f22d1` | Phone backups read page by page. The decrypted messages stay on disk until the import ends. |
| `78e11847` `89fa8ca7` | Only for video calls without graphics acceleration, and for screen sharing on Linux. |
| `d9e4caf5` | Faster search in the forward window, small gain. |
| `e14661a6` `48f7c0f7` | New features: noise suppression, icons in the label badge setting. |

The next cherry-picks will conflict more often, because Zalos has split `ZaloClient` and `CallBridge` into smaller files.
