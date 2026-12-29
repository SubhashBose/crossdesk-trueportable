# True portable build

This branch changes the portable Windows build so that its own data stays in
the application folder. The installed build behaves as upstream does.

| Data | Upstream portable | This branch |
| --- | --- | --- |
| Saved connection and unlock passwords | Windows Credential Manager | `data\vault.json`, encrypted |
| Last display mode, audio defaults | `HKCU\Software\CrossDesk` | `data\state\` |
| Key files | Tied to one Windows account | Follow the permissions of the folder, encrypted if you want |

Keep the path of the CrossDesk folder at 80 characters or less, for example
`C:\CrossDesk`. Recent connections have long file names, and Windows cannot open
them from a longer path. CrossDesk shows a warning at startup in that case.

## Master password

- The window appears only when a saved password is needed or stored. Without
  saved passwords it never appears.
- It stays unlocked until CrossDesk exits. An unanswered window closes after
  two minutes.
- The first saved password asks you to create the master password. Cancel to
  continue without saving. The next connection with **Remember password**
  asks again.
- It cannot be recovered. To start over, exit CrossDesk and delete
  `data\vault.json`, then save the passwords again. If **Protect device key**
  is on, read that section first.
- Passwords that an earlier version stored in Credential Manager are not
  imported. Enter them once more.

The vault uses scrypt and AES-256-GCM.

The vault does not cover this device's own key and access passwords. Without the
option below, anyone who copies the folder can use them. A password for a
network proxy is stored in `data\` but works only on the computer where it was
entered.

## Protect device key (optional)

Right-click the tray icon and choose **Protect device key...**. This encrypts:

| File in `data\` | Contents |
| --- | --- |
| `trusted-devices\identity.json`, `identity.json` | This device's private key |
| `trusted-devices\devices.json` | The devices it trusts |
| `lan\identity.json`, `lan\password-key` | Password for direct IP connections |
| `secure_cache*.enc`, `server_identities.json` | Device IDs and their access passwords |

- CrossDesk then asks for the master password at every start, also after a
  crash. Until someone enters it, nobody can connect to this PC. Cancel closes
  CrossDesk.
- The device ID, passwords and pairings stay the same. Choose the menu item
  again to turn protection off.
- **Do not delete `data\vault.json` while protection is on.** Without that file
  and the master password, the device ID, pairings and passwords are lost. To
  start over as a new device, exit CrossDesk and delete `data\vault.json` and
  the files above.
- Earlier copies of the folder stay readable, and deleted files may be
  recoverable from the drive. Delete old copies, and change the access
  passwords if someone may have copied the folder.
- `CrossDesk.exe --device-...` commands work only while CrossDesk is running.
- While it is on, CrossDesk refuses unencrypted versions of these files, so
  nobody can add their own device to the trusted list. It cannot protect against
  someone who replaces `CrossDesk.exe` or restores an older encrypted file.

**Not encrypted:** `lan\private-key.pem`, settings, connection history and logs.

## Lock screen and UAC prompts

Windows shows these only to a system service. There are two ways to get one:

| | Run as administrator | Settings > Lock Screen Service |
| --- | --- | --- |
| Service | Temporary | Permanent |
| Admin prompt | At every launch | Once |
| After CrossDesk exits | Removed | Stops, but stays registered |

The temporary service is registered at launch and marked for removal right
away, so Windows also removes it after a crash. After a power loss Windows
removes it at the next startup. It works while a user is signed in, not
after signing out.

While it is active, Settings shows the service as installed. Using **Repair**
there makes it permanent. A permanent service, or one that belongs to another
copy of CrossDesk, is never replaced or removed.

## Update checks

The portable build does not contact the update server by itself. Right-click the
tray icon and choose **Check for updates automatically** to turn that on. Then it
checks at startup and every six hours. **Check for updates** in the About window
always works.

An update offered there is the upstream version, without the changes described
here. Build this branch again after merging upstream instead. While automatic
checks are off, look for new upstream versions from time to time, because they
can contain security fixes.

## Still outside the folder

- Received files go to the Desktop unless you choose another folder.
- Temporary files for clipboard transfers and the privacy screen use `%TEMP%`.
- While a virtual display starts, its driver may read a display mode list from
  `C:\VirtualDisplayDriver` or `C:\Windows\Temp\CrossDeskVDD`, sometimes through a
  temporary `HKLM\SOFTWARE\MikeTheTech` key. CrossDesk removes them right after.
- The permanent Lock Screen Service and the display and audio drivers are
  registered in Windows, and only when you use those features.

`CrossDesk-Portable-Cleanup.cmd` removes the service, CrossDesk's registry keys,
old Credential Manager entries and the virtual display drivers: the current one
and the one that versions before December 2026 used. Run it from the CrossDesk
folder, because it needs `CrossDesk.exe` to remove the current driver. If it is
not certain that CrossDesk installed the old driver, the script asks
separately. The machine registry key stays as long as a driver does. Uninstall
VB-CABLE in Windows Settings > Apps.

The script also cleans up after the installed version, once that is uninstalled.
Tick **Also delete local CrossDesk data** in the uninstaller, because the script
does not remove its settings in AppData.

## Building and releasing

1. In **Actions > Build and Release > Run workflow**, choose `true-portable`
   and enter the hotfix number of the latest upstream release as the patch
   number (`4` for `v1.7.13-4-...`). Without it, other devices report this
   build as outdated.
2. When the platforms you need have finished, run **True portable release**.
   It publishes the files of the last finished build, whatever succeeded. To
   release a build that is still running, enter the number from its URL.

GitHub shows **Run workflow** only for workflows on the default branch, so
make `true-portable` the default branch of the fork.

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
