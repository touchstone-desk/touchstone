# Design your Touchstone's screen

Edit **screen.cjs** in this folder. The Touchstone app shows every save straight away. When you like it, choose **Send to Touchstone**. The easiest way is to choose **Redesign with Claude…** in the app and paste the copied prompt into Claude Code or Codex.

Check a design from Terminal:

```sh
/Applications/Touchstone.app/Contents/MacOS/Touchstone --check
```

To start again, delete screen.cjs. The app then uses its own copy of the dashboard.

## A complete screen

```js
module.exports = ({w,h,page,box,text,hit}) => {
  page('home','#102030')
  text(0,h/2-100,w,'{clock}',48,'#ffffff','center')
  box(w/2-120,h/2,240,64,'#d0f678',18)
  text(w/2-120,h/2+17,240,'{play}   {timer}',24,'#102030','center')
  hit(w/2-120,h/2,240,64,'timer')
}
```

## Drawing

The screen is 800 × 480, measured from the top left. Whole numbers only. Later items cover earlier ones. The function also runs once with `portrait` true at 480 × 800; the device uses the wide version.

- `page(name, colour)` starts a page. You need one called `home`, and can have 12.
- `box(x, y, width, height, colour, radius = 0, when = '')`
- `text(x, y, width, words, size, colour, align = 'left', when = '')` draws one line. Sizes are 14, 18, 20, 24, 32, 40 and 48. Use 20 or more for anything read from a chair.
- `line([[x, y], [x, y], …], colour, weight = 1)` joins 2 to 128 points.
- `hit(x, y, width, height, action, when = '')` makes an area you can tap. Make it at least 48 high.

**Actions:** `go:page`, `toggle:flag`, `set:flag`, `clear:flag`, `send:name` (tells agents on the Mac), `timer` (start or pause) and `reset` (25 minutes).

**Flags:** `when` shows an item only while a flag is set, or put `!` in front for the opposite. A tap changes a flag at once on the device. Sending a new design clears them.

**Words that change by themselves:** `{clock}` `{date}` `{timer}` and the symbols `{play}` `{pause}` `{reset}` `{check}` `{arrow}` `{back}` `{close}`. Other text is plain ASCII, up to 160 characters a line.

## Your notes and agents

```js
const {readNotes, readAgents, title, liveMark} = require('./notes.cjs')
const {wrap, fit, clip, measure} = require('./text.cjs')
```

- `title()` gives the display's own name, for the top of the screen.
- `readNotes()` gives open notes, oldest first: `{id, text, days, now}`.
- `readAgents()` gives agent updates, those that need you first: `{id, name, state, detail, waiting, since}`.
- Put `hit(0,0,1,1,liveMark(__filename),'design')` on the home page to have the app keep the device up to date as notes change.
- Naming a tap `toggle:` plus a note's id ticks that note off. Naming a page with a note's id makes opening it choose that note as the one you're doing. It works the same on the display and in the app's window.

A design can only draw. It cannot open files, run programs or use the network.
