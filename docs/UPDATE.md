# Updating

ZeroOS updates itself over the network. No SD card re-flash, and it does not
matter how the Cardputer is online: Wi-Fi, the built-in Ethernet port, a
tethered phone or Tailscale. A PC on the same network can also push a build
straight to it.

## On the device

Open **Update** (or **Settings > Software update**). It looks for a newer
version at once. If there is one, **Enter** installs it: download, install,
and the home screen restarts on the new version. A minute or two in all.

- It won't start under 20% battery unless the Cardputer is plugged in.
- Your files, settings, Wi-Fi networks and sign-ins are not touched.
- Nothing checks in the background (that would cost battery). It looks when
  you open the app.

From a terminal or over SSH, the same thing:

```sh
sudo zeroos-update check
sudo zeroos-update install
sudo zeroos-update rollback      # back to the version before the last update
zeroos-update status
```

## Beta channel

A device can take test versions before everyone else. Most people should stay on the
default, the **stable** channel: final versions only. On the **beta** channel a device gets:

- each test version of ZeroOS (such as `0.9.14-rc1`) as soon as it's published, and each final
  version too, so it never falls behind stable;
- the apps' beta versions: changed apps reach beta devices first, and everyone else only once
  they've been tried.

Beta versions are tested less: they pass all of CI, but nobody may have booted them on a
Cardputer yet. To switch, over SSH or in the Terminal:

```sh
sudo zeroos-update channel beta     # test versions too
sudo zeroos-update channel stable   # final versions only (the default)
zeroos-update channel               # which one this device is on
```

Then open **Update** (and **Apps**, U for updates) as usual. Going back to stable doesn't take a
beta version off: the device stays on it until a newer final version comes out. To go back at
once, `sudo zeroos-update rollback` puts the version before it back on.

The channel is the `CHANNEL=` line in `/etc/zeroos/update.conf`. Beta devices look at the
release tagged `beta` instead of the newest release: on this repository for ZeroOS, and on
each GitHub source in `/etc/zeroos/apps.sources` for apps (a source with no `beta` release is
read as before). An `UPDATE_URL` of your own is used as it is on either channel.

## Reporting from a beta

A beta device shows how it's doing and makes it easy to say so:

- **In the corner.** CPU use, memory used and frames drawn per second, small in the
  bottom-right corner of every screen, updated each second: `CPU 12% RAM 214M 30fps`. A still
  screen draws nothing, so it reads about 1 fps; scrolling or an animation shows the real rate.
  Settings, Display, Performance readout chooses when it shows: **On beta** (the default: while
  the device is on the beta channel), **On** (on any channel) or **Off**. It costs a little
  battery: the screen is redrawn once a second. `ZS_METRICS=1` or `0` in ZeroShell's environment
  overrides the setting.
- **System > Report** (Left or Right to the third page). The main numbers in one block, to
  photograph, and a QR code: scan it with a phone and GitHub opens a new issue with them as its
  title. Add what happened and submit.
- **Slow moments.** While the readout is on (on beta, or set to On), ZeroShell writes down every moment the screen
  didn't answer for 50 ms or more (one pass of its main loop: an app's work, drawing, or the
  UI being read back from swap), with the time and the app that was open, in
  `~/.local/state/zeroos/slow-frames.log`. `ZS_SLOW_MS` changes the 50.
- **`zeroos-report`** over SSH prints the full report: version, channel, how long after the
  kernel ZeroShell started, CPU load, temperature and power warnings (`throttled`), memory, swap,
  storage, how much of the home screen is in RAM, the slow moments since boot (the worst five,
  and which apps), the biggest processes, failed services, the last crashes and, with `sudo`,
  the errors logged since boot. `zeroos-report --short` prints the one-line version and the issue link.

```sh
ssh -t pi@cardputer.local 'sudo zeroos-report'
```

Nothing is sent anywhere by itself: the report is only printed or shown. It leaves out Wi-Fi
names, addresses and file names.

## It says "Up to date" but a newer release exists

This happens on a Cardputer set up from the project's old home
(`hartj77-blip/cardputer-zero`, versions 0.1.x). It still asks the old address,
where 0.1.1 is the last version. Point it at this repository once:

1. Open the **Terminal** app on the Cardputer, or from a PC on the same
   network run `ssh pi@cardputer.local`.
2. Run this one line (copy it exactly):

   ```sh
   sudo sed -i 's#cardputer-zero#CardPuter-OS.4ME-U#' /etc/zeroos/update.conf
   ```

3. Open **Update** again. It now finds the newest version; press **Enter**
   to install it.

To see which address a device asks, run `cat /etc/zeroos/update.conf`. If you
would rather not type anything, flash the newest image instead (README,
Install); that erases the card.

## It says the package system "needs repair first"

Up to ZeroOS 0.3.2, Update and Apps stopped with this message when an earlier
install had been left half done (a power cut, or an app's extra that would
not set up). From 0.3.3 they run the repair themselves, and Update also waits
for Apps to finish what it is installing instead of failing.

A device on 0.3.2 or older has to be repaired once by hand before it can take
the newer version. From a PC on the same network:

```sh
ssh -t pi@cardputer.local "sudo apt-get -f install -y; sudo dpkg --configure -a"
```

Then open **Update** again. Flashing the newest image (README, Install) also
works, and erases the card.

## From a PC, over Ethernet or Wi-Fi

For trying a build that is not a release yet. The PC and the Cardputer need
to reach each other: both on the same router or switch (Ethernet or Wi-Fi),
or both on Tailscale.

```sh
image/package.sh build/device/zeroshell      # makes build/update/zeroos_<version>_arm64.deb
tools/push-update.sh cardputer.local         # sends the newest package and installs it
```

`push-update.sh` takes any `[user@]host` and, as a second argument, any
package: one from a release, or the `zeroos-package` artifact that CI builds
for every pull request. It copies the package over SSH and runs
`zeroos-update install-file` there, so the same checks and the same rollback
apply.

A Cardputer flashed before updates existed has no `zeroos-update` yet.
`push-update.sh` notices, installs the package directly that once, and from
then on the device can update itself.

**(measure)** An Ethernet cable straight from PC to Cardputer, with no router,
should work through `cardputer.local` (both ends give themselves link-local
addresses). Not tried on the real unit yet.

## Publishing an update

On GitHub, open **Actions**, choose
[Release](https://github.com/hartj77-blip/CardPuter-OS.4ME-U/actions/workflows/release.yml),
press **Run workflow**, type the version (such as `0.4.0`) and press the green button. It
releases the newest commit on `main` and tags it `v0.4.0`.

Pushing a tag does the same, for a commit that is on `main` (a tag on any other branch is
refused, since only `main` has been through a reviewed pull request):

```sh
git tag v0.4.0
git push origin v0.4.0
```

The **Release** workflow builds ZeroShell for arm64, makes the package and
publishes a GitHub release with two files: `zeroos_0.2.0_arm64.deb` and
`zeroos-update.manifest`. Devices look at the newest release, so they see it
the next time someone opens **Update**. The tag is the version.

The SD card image follows: once the release exists, the same workflow builds
the full image (about 10 minutes on the arm64 runner) and attaches it to the release as
`zeroos-cardputerzero-arm64.img.xz` with a `.sha256`, so the README's download
link always gives new users the newest version. To attach an image to a
release by hand (or replace one), run **Build image** from the Actions tab with
that release's tag in *release_tag*.

It first runs all of CI on the tagged commit (simulator, screenshots, browser
build, device build, update tests) and publishes nothing if any of it fails.
A tag with a `-`, such as `v0.3.0-rc1`, is published as a pre-release:
devices on the stable channel only look at the latest full release, so it
reaches only devices on the [beta channel](#beta-channel) (or one you install
it on by hand with `tools/push-update.sh`). Every version, test or final, is
also copied into the release tagged `beta`, which is where beta devices look; a
re-run of an older version never replaces a newer one there. A device on
`0.3.0-rc1` takes `0.3.0` when it comes out: `zeroos-update` compares a test
version as `0.3.0~rc1`, which sorts before `0.3.0` (dpkg alone would sort it
after).

Builds between releases get versions such as `0.2.0+3.gabc1234` (three commits
after v0.2.0), which count as newer than 0.2.0 and older than 0.2.1
(`image/version.sh`).


### What's new

After an update, the first time ZeroShell starts it shows the notes of the new version (and of
any versions skipped, up to three) instead of Home, once. Enter or Esc goes on to Home, and
"what's new" in the home search shows them again. The notes are
[`image/stage-zeroos/files/whats-new`](../image/stage-zeroos/files/whats-new), installed as
`/usr/lib/zeroos/whats-new`: write the new version's lines at the top of it before running
the Release workflow. Someone on a version from before this screen sees only the new
version's notes; a new owner sees the welcome tour instead.

## How it works

| Part | Job |
| --- | --- |
| `image/stage-zeroos/payload.sh` | The list of every file ZeroOS owns: ZeroShell, its services, scripts and settings. |
| `image/package.sh` | Packs that list into one Debian package, `zeroos`, and writes the manifest (version, file name, SHA-256, size). |
| Image build | Installs the very same package, so a flashed card and an updated one hold the same files. A copy stays on the card as the first version to roll back to. |
| `/usr/bin/zeroos-update` | On the device, as root: reads the manifest, compares versions with `dpkg`, downloads, checks the SHA-256, installs. |
| `zeroos-update.service`, `zeroos-update-check.service` | How ZeroShell (which runs as `pi`) starts the two jobs; a polkit rule allows it. Progress goes to `/run/zeroos/update.status`. |
| `zeroos-security-updates.timer` | Debian's security updates, by themselves ([below](#debian-security-updates)). |
| `/etc/zeroos/update.conf` | Where to look. `UPDATE_URL` is the GitHub releases of this repository by default. Your edits survive updates. |

**If the new version is broken.** After installing, `zeroos-update` restarts
ZeroShell and watches it for 10 seconds. If it does not stay up, the previous
package is put back, ZeroShell restarts on it and the app says **Update
undone**. The last two packages are kept in `/var/lib/zeroos/update/`
(`current.deb`, `previous.deb`), which is also what `rollback` uses.

**Your own update server.** Any web server that holds the two files from
`build/update/` will do, for a device with no route to GitHub:

```sh
cd build/update && python3 -m http.server 8000
# on the Cardputer, in /etc/zeroos/update.conf:
#   UPDATE_URL=http://192.168.1.20:8000
```

## What an update does not change

An update replaces ZeroOS's own files. It does not touch:

- **Debian packages** (the kernel, drivers, Chromium, Tailscale...). Their
  security updates install by themselves ([below](#debian-security-updates));
  the rest update the Debian way: `sudo apt update && sudo apt full-upgrade`.
  The kernel is pinned by the image; a new kernel means a new image.
- **Boot settings** (`config.txt`, `cmdline.txt`) and the initramfs.
- A release that needs a new Debian package says so in its notes; until
  then the feature that needs it reports that the tool is missing.

For those, flash a new image: the newest is always at
[releases/latest](https://github.com/hartj77-blip/CardPuter-OS.4ME-U/releases/latest)
(see the README's Install section), or run the **Build image** workflow.

## Debian security updates

Debian's security updates install by themselves, with nothing to press.
`zeroos-security-updates.timer` starts `/usr/bin/zeroos-security-updates`
15 minutes after boot and every 6 hours after that; it does the work at most
once a day:

1. Finishes anything a cut-short run left half installed.
2. `apt-get update`. Offline: tries again next time.
3. Asks apt what it would upgrade, and keeps only the packages whose new
   version comes from Debian's security archive (label `Debian-Security`).
4. Installs those with `--only-upgrade --no-remove`, keeping configuration
   files you edited. It never removes a package and never restarts the
   device; a shutdown waits (up to 15 minutes) for it to finish.

It skips a run while the battery is under 40% and not charging, and while
Apps or Update is using the package system (Apps waits for it instead).
It runs at the lowest CPU and disk priority. Debian's other updates,
Raspberry Pi's packages (kernel, firmware), ZeroOS and the apps are left
alone. Debian's own `apt-daily` timers stay off (docs/PERFORMANCE.md).

```sh
zeroos-security-updates status       # when it last ran, and what it installed
sudo zeroos-security-updates now     # run it now, whatever the battery
sudo systemctl disable --now zeroos-security-updates.timer   # turn it off
```

Devices updated from an older ZeroOS get it with the update; it's on in the
image too. `image/tests/security-updates-test.sh` tests it with stand-ins
for apt and dpkg.

## Trust

The download must match the SHA-256 in the manifest, which catches a
damaged or cut-off download. The manifest comes from the same place as the
package, so the checksum says nothing about *who* made it: whoever controls
the update address, or the network between it and the Cardputer, can serve
their own package, and its install scripts run as root. So:

- The default address is GitHub over HTTPS: you trust whoever can publish
  releases on the repository.
- Plain `http://` is only accepted for your own network: `localhost`,
  private addresses (`10.*`, `172.16-31.*`, `192.168.*`), Tailscale
  (`100.64-127.*`, `*.ts.net`) and `*.local`, `*.lan`, `*.home.arpa` names.
  Anyone on that network could still swap the package. Anything else over
  `http://` is refused unless `/etc/zeroos/update.conf` also says
  `ALLOW_HTTP=1`.
- The manifest must also be signed with ZeroOS's release key (below), and the manifest holds
  the package's SHA-256, so neither the address nor the network matters, only the key.

## Signatures

ZeroOS checks an Ed25519 signature on the update manifest and on each app source's
`zeroos-apps.index`. Every package's SHA-256 is in one of those two lists, so a valid signature
covers the packages too.

- **On the device**, `/usr/lib/zeroos/verify` checks them. `/usr/share/zeroos/keys/signers`
  says which key signs what: `update` for ZeroOS updates, and each of this project's two app
  sources. The keys are the `.pem` files next to it. Your own keys can go in `/etc/zeroos/keys`,
  in the same layout (for example, to sign your own update server's manifest).
- **The release key** (`zeroos-release.pem`) has shipped since ZeroOS 0.8.1, so a manifest or
  index from this project without a valid signature is refused. A `signers` line whose `.pem`
  file isn't there does nothing. Update says
  "The update isn't signed with ZeroOS's key". Apps leaves that source's apps out of its list
  and keeps the others. A source with no key (M5Stack's store, or one you added) is taken as
  before.
- **Signing happens in the release workflows.** The private key is the secret
  `ZEROOS_SIGNING_KEY` of the repository's `release` environment, and `tools/sign-release.sh`
  writes `zeroos-update.manifest.sig` and `zeroos-apps.index.sig`. If ZeroOS ships a key and the
  secret is missing or doesn't match, the release stops rather than publish lists that devices
  would refuse.

Turning it on, once:

1. On your own computer, from this repository: `tools/signing-key.sh ~/zeroos-release-key.pem`.
   It writes the private key there (keep it safe, out of any repository) and the public key to
   `image/stage-zeroos/files/keys/zeroos-release.pem`.
2. Add the private key as the `ZEROOS_SIGNING_KEY` secret of a `release` environment in **both**
   repositories (Settings > Environments, or the `gh secret set` lines in the script). Add
   yourself as a required reviewer there too: then nothing reaches devices until you approve it,
   even if someone gets push access.
3. Publish an Apps release (Actions > Release > Run workflow in the Apps repository), so its
   index is signed before any device starts checking.
4. Commit the public key to `main` and release ZeroOS. Devices check from that version on.

The key is a GitHub secret, so this guards against a changed release file, a stolen token that
can upload files, and a push that skips review (with a required reviewer). Anyone who can read
the environment's secrets can still sign. For more, keep the key offline and sign
`zeroos-update.manifest` by hand with `tools/sign-release.sh` before publishing.

If an update stops part-way (power cut mid-install), the next update first
finishes it with `dpkg --configure -a`. If the new package won't install,
the old one goes back on, and the Update app says which version you're on;
if even that fails it tells you to run `sudo dpkg --configure -a`.

## Not yet tested on hardware

- The whole path on a real Cardputer: download speed, how long ZeroShell is
  away during the restart **(measure)**.
- An update while Dock mode, the Terminal or the camera has the screen.
- The direct Ethernet cable, as above.

`image/tests/update-test.sh` covers the logic on a PC with stand-ins for
`dpkg -i` and `systemctl`: finding an update, refusing a bad checksum or an
odd manifest, installing, rolling back by hand, and rolling back a version
that keeps crashing. CI runs it on every pull request.
