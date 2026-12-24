# Upstream

This is a hardfork of [Zalos](https://github.com/cpfriend1721994/zalos). No changes are sent back.

| | |
| --- | --- |
| Base tag | `v1.7.1` |
| Base commit | `0e990006` |
| Last reviewed | `0e990006` (2026-12-24) |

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
