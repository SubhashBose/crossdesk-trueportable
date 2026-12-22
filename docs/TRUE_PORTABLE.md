# True portable build

This branch changes the portable Windows build so that its own data stays in
the application folder. The installed build behaves as upstream does.

| Data | Upstream portable | This branch |
| --- | --- | --- |
| Saved connection and unlock passwords | Windows Credential Manager | `data\vault.json`, encrypted |
| Last display mode, audio defaults | `HKCU\Software\CrossDesk` | `data\state\` |
| Key files | Tied to one Windows account | Follow the permissions of the folder |

## Master password

- The window appears only when a saved password is needed or stored. Without
  saved passwords it never appears.
- It stays unlocked until CrossDesk exits. An unanswered window closes after
  two minutes.
- The first saved password asks you to create the master password. Cancel to
  continue without saving.
- It cannot be recovered. To start over, exit CrossDesk and delete
  `data\vault.json`, then save the passwords again.
- Passwords that an earlier version stored in Credential Manager are not
  imported. Enter them once more.

The vault uses scrypt and AES-256-GCM.

**Not covered:** this device's own identity, its access password and the
trusted-device keys. CrossDesk needs them at every start, before anyone could
type a password. Anyone who copies the folder can use them, so protect the
folder, for example with BitLocker To Go. A password for a network proxy is
stored in `data\` but works only on the computer where it was entered.

## Still outside the folder

- Received files go to the Desktop unless you choose another folder.
- Temporary files for clipboard transfers and the privacy screen use `%TEMP%`.
- The Lock Screen Service and the display and audio drivers are parts of
  Windows, and are installed only when you use those features.

`CrossDesk-Portable-Cleanup.cmd` removes the service, registry values and old
Credential Manager entries. Drivers must be removed in Windows.

## Merging upstream

```sh
git remote add upstream https://github.com/kunkundi/crossdesk.git   # once
git fetch upstream
git switch dev && git merge --ff-only upstream/dev
git switch true-portable && git merge dev
python3 scripts/check_portable_storage.py
xmake lua apps/desktop/tests/true_portable_scope_test.lua true
```

New code is in `apps/desktop/src/portable/` and is wired up in
`apps/desktop/xmake/true_portable.lua`. Two upstream files are replaced in the
portable build: `common/credential_store.cpp` and `common/private_file.cpp`.
When a merge changes either one, check whether the replacement needs the same
change:

```sh
git diff ORIG_HEAD HEAD -- apps/desktop/src/common/credential_store.cpp apps/desktop/src/common/private_file.cpp
```
