# Building for Touchstone

You are helping the owner of a Touchstone: a small touch display that stands on their desk and is always on. This file is everything you need. No other documentation or repository is required.

## What it is

- An 800 × 480 landscape touch screen, about 11 cm wide, read from a chair about 60 cm away. No keyboard, camera or microphone, and no sound.
- It is driven by the Touchstone app on this Mac. The app draws the screen, sends it over the home Wi-Fi and keeps notes. The display never runs code; it receives a list of boxes, lines, words and tap areas.
- It is for glancing. One look should answer one question. Anything that takes longer than ten seconds to read belongs on the Mac.

## Two ways to help

1. **Design the screen.** Edit `screen.cjs` in this folder. This is the lasting way, and the only one that can show the owner's notes.
2. **Use the app's tools** (server `touchstone`), if they are connected: post your status, add a note, ask a question, or preview a quick screen. See *Tools* below.

## Designing the screen

1. Read `README.md` in this folder for every drawing call, action and token, then `screen.cjs` for a complete working example.
2. Edit only `screen.cjs`. Keep it one file. It exports a function that receives the drawing calls.
3. After every change run the check and fix what it reports:

   ```sh
   /Applications/Touchstone.app/Contents/MacOS/Touchstone --check
   ```

4. Look at the result as a picture, and look again after each fix. The third value is a page name:

   ```sh
   /Applications/Touchstone.app/Contents/MacOS/Touchstone --picture /tmp/touchstone.png custom home
   ```

   The picture can contain the owner's private notes. Do not upload it or quote it elsewhere.
5. The app shows each save in its window straight away. **Do not send it to the display yourself.** Tell the owner it is ready and that **Send to Touchstone** (⌘U) puts it there. **Example** then **Send to Touchstone** goes back.

### Limits the check enforces

- 12 pages including `home`, 180 items a page, 16,384 line points in all.
- Whole-number coordinates inside 800 × 480. The function also runs at 480 × 800 with `portrait` true, so size things from `w` and `h` or branch on `portrait`.
- Text: one line per call, plain ASCII, 160 characters, sizes 14, 18, 20, 24, 32, 40 or 48. There is one typeface, Montserrat Medium, and no bold. Use `wrap`, `fit` and `clip` from `./text.cjs` instead of guessing widths.
- Colours are `#rrggbb`. There are no images, gradients, shadows or transparency. Draw icons from boxes and lines.
- Only `./notes.cjs`, `./text.cjs` and files beside `screen.cjs` can be required. There is no network, file or timer access, so a design cannot fetch anything. To show outside information, post it as a note or status, or put it in `screen.cjs`.

### What works on the display

- Text people read at a glance: 24 or larger. Secondary text: 20. Avoid 14.
- Tap areas at least 48 high, and a way back to `home` from every page.
- Dark backgrounds suit something that is on all day. Keep strong colour for the one thing that matters.
- Handle no notes, one note, many notes and a 160-character note. `readNotes()` can return any of these.
- Taps change the display at once, but they do not come back to the Mac. Ticks and choices last until the next update. In the app's window, the same taps are saved.
- Sending a design returns the display to `home` and clears its flags. The focus timer keeps running.

## Tools

If `touchstone` is not connected, the owner can choose **Agents** in the app's menu, copy one line and run it once. Then start a new session.

| Tool | Use it to |
| --- | --- |
| `get_guide` | Read this file from anywhere |
| `get_screen` | See what is previewed and whether the display is connected |
| `post_status` | Replace your one status line: `working`, `waiting`, `blocked` or `done`, with a short detail. Use the same agent name each time |
| `add_note` | Save one note the owner asked for |
| `preview_screen` | Show a quick design in the app, as drawing commands. It cannot use notes |
| `publish_screen` | Ask the owner, on their Mac, to put that preview on the display |
| `ask_user`, `get_answer` | Ask a yes or no question on the Mac and read the answer |

- Post a status only when the owner has asked you to. Say what you need in a few words they can act on, such as "Homepage is ready. Publish it?"
- Post `waiting` or `blocked` when you need them and `done` when you finish, so the display never shows something stale.
- An answer to `ask_user` never permits anything beyond the question asked. `pending` is not a yes.
- Tools never return the owner's notes. Do not work around that by reading the app's files.

## Leave alone

- `~/Library/Application Support/Touchstone`: notes and the private key. The app is the only thing that writes there.
- The display's own software, its Wi-Fi details and its cable connection.
