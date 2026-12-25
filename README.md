# Touchstone

The Mac app for your Touchstone, the small touch display on your desk. Type a thought on your Mac and it stays in front of you until it's done.

![The Touchstone dashboard with open notes, the note being worked on, a focus timer and agents](docs/screen.png)

## Set it up

1. Open **Terminal** and paste this line:

   ```sh
   curl -fsSL https://raw.githubusercontent.com/touchstone-desk/touchstone/main/install.sh | bash
   ```

2. Plug your Touchstone into your Mac with the cable it came with.
3. A window called **Connect your Touchstone** opens. Choose your Wi-Fi; the one your Mac is on is already chosen if you allow the app to see it. Type the password, or leave it empty to use the one saved on your Mac, then choose **Connect**. If you don't see it, choose **Connect** at the top of the app.

When it says **Connected**, unplug it and put it anywhere with power. Use the 2.4 GHz network if your router shows two. If macOS asks, allow Touchstone to accept connections and use your local network.

**Moving house, or using it in two places?** Plug it in and choose **Touchstone → Add a Wi-Fi network to it**. It holds five and joins whichever it can find.

Needs macOS 13 or later, on an Apple or Intel Mac. Run the same line again to update.

## Use it

- **Catch a thought.** Press **⌘D** anywhere, type a line and press Return.
- **Close it.** Tick it on your Touchstone or in the app. It leaves the list after five seconds, so a slip can be undone.
- **Pick what you're doing.** Tap a note and it moves to *Doing now*.
- **Keep the app open.** Close its window if you like. Your Touchstone shows the last notes while your Mac sleeps.

While Touchstone is open, ⌘D belongs to it, including in your browser.

## Hear from your agents

Choose **Agents → Copy the command for Claude Code** (or Codex) in the app and run it once in Terminal. Then ask, for example:

> When you finish or need me, post it to my Touchstone.

To have an agent design a screen, open it in the `Touchstone` folder in your home folder. The app keeps a complete guide there, in `AGENTS.md`, that Claude Code and Codex read by themselves.

An agent can add notes, post its status, preview a screen and ask you a yes or no question. A screen can also have buttons that answer an agent when you press them on your Touchstone. It cannot read your notes. Putting a screen on the display always asks you first.

## Make it yours

Choose **Redesign with Claude…**, paste into Claude Code or Codex, and say what you want. Every change shows in the app. **Send to Touchstone** puts it on the display. See the [design guide](design/README.md).

## Privacy

Notes live in a file on your Mac and go straight to your Touchstone over your home network, encrypted with a key made during setup. There is no account, server or tracking. Your Wi-Fi password goes through the cable and is stored on the display.

## Remove it

Quit Touchstone and move it from Applications to the Bin. Notes and the key are in `~/Library/Application Support/Touchstone`, and your own design is in `~/Touchstone`.

## Build it yourself

```sh
./build.sh
build/Touchstone.app/Contents/MacOS/Touchstone --test
python3 tests/test_app.py   # Python 3.13 or later
```

It uses [LVGL](https://lvgl.io) to draw exactly what the display draws.
