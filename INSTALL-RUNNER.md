# Your Mac as the macOS build machine

GitHub builds the macOS versions on your own Apple Silicon Mac. That costs no
GitHub minutes, builds natively for Apple Silicon, and tests the plugins on the
same kind of chip you use. Setting it up takes about 10 minutes, once.

## 1. Install the build tools

In Terminal:

```bash
xcode-select --install            # Apple's compilers (skip if already installed)
brew install cmake ninja          # needs Homebrew: https://brew.sh
```

You need about 6 GB of free disk space for JUCE and the build folder.

## 2. Register the Mac with the repository

1. On GitHub, open **Omnico-Audio/vector-core**, then **Settings → Actions → Runners → New self-hosted runner**.
2. Choose **macOS** and architecture **ARM64**.
3. Run the commands that page shows in Terminal. They download the runner into an `actions-runner` folder and run `./config.sh` with a one-time token.
4. When `config.sh` asks questions, press Return to accept every default. The default labels (`self-hosted`, `macOS`, `ARM64`) are exactly what the workflow looks for.

## 3. Keep it running in the background

Still in the `actions-runner` folder:

```bash
./svc.sh install
./svc.sh start
```

The runner now starts on its own whenever you're logged in. Under
**Settings → Actions → Runners**, it shows as **Idle** (green) when it's ready.

To pause it: `./svc.sh stop`. To start it again: `./svc.sh start`.

## How builds work now

| What you do | What builds |
|---|---|
| Push to `main` | Windows and Linux on GitHub, only the plugins that changed |
| **Actions → Build → Run workflow** | Your choice: all platforms, Mac only, or Windows + Linux |
| Publish a release (tag `v…`) | Everything on all platforms, then one zip per plugin per platform on the release |

- **The Mac must be on and awake** for a Mac build. If it's asleep, the job waits in the queue and starts when the Mac wakes.
- **The first Mac build takes 20–40 minutes** because it compiles JUCE. Later builds reuse that work and take a few minutes.
- **Editor windows may flash open** during the check: pluginval opens each plugin's window natively on Apple Silicon.
- Builds stay inside `actions-runner/_work`. Nothing is installed into your plug-in folders.

## Safety

The runner runs this repository's workflow under your macOS account. That's fine
for a private repository that only you and your team push to. Don't use it on a
public repository, and don't add pull-request triggers from forks to the workflow.
