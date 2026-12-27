# Mods

The game stays as it was. Anything extra is a **mod**, and every mod is **off until you switch it on**.

## For players

- The native game shows a switch for each mod on its F10 page (**Mods**). That page is the only place to
  switch them; mod support in the emulator comes later.
- **Only the mods that come with a release run.** They are in its `mods` folder. Player-made mods come later:
  they need to be shut in a process of their own first, so that a bad one can't harm your game or PC.
- **The files in `mods` are not checked for changes.** Whatever is in that folder runs when you switch it on, so
  don't put files from anyone else there. An update of the game puts its own versions back.
- A mod only draws on the screen, reads the keys you press and talks to the server you play on. It cannot read
  or write your files, start programs or reach the internet on its own, and it is told nothing about enemies or
  positions.
- If a mod keeps failing it is switched off until you restart the game, and the game tells you.

### Chat

Text chat with your fireteam and everyone online, on the right of the screen. A line fades after a few seconds; open the chat to read
back. Slurs and threats are never sent. Swearing is; "Hide bad language" in F10 > Mods > Chat stars it out for you.

| Key | Does |
|---|---|
| Enter (you can change it) | open the chat; send |
| Tab | change the channel (fireteam, global) |
| Esc | close, keeping what you typed |
| Up / Down | your earlier messages |
| Page Up / Page Down, mouse wheel | scroll back |

Type `/g `, `/f ` or `/w name ` to switch to global, fireteam or a whisper; `/r ` answers the last whisper.
`/mute name` hides someone for you, `/mute` alone lists who is hidden. `/help` lists the server's commands. While the box is open the game gets no keys.

### Item maker

Your own guns, armor, sparrows and shaders, put together from what the game has ([lab/item-maker](../lab/item-maker/README.md)). It is not on the
F10 page: it is switched on its own page (**Your items in the game**, off until you switch it on), opened with **Item maker**
in the item manager. **This PC** only.

## For mod authors

A mod is a folder named after its id (`a-z`, `0-9`, `-`), with a `mod.json` ([schema](schema/mod.schema.json),
[the chat mod's](chat/mod.json)) and a script. A whole `main.js`, with this in its `mod.json`
`"settings": [{"key": "hide", "type": "key", "label": "Hide", "default": "f8"}]`:

```js
// shows how long you have been in the game, and hides on a key press
let shown = true, seconds = 0;
mod.every(1, () => { seconds++; });
mod.on('key', ev => {
    if (ev.down && !ev.repeat && ev.key === 'f8') {
        shown = !shown;
        return true; // the game doesn't get this key
    }
});
mod.on('draw', () => {
    if (!shown || mod.game.where === 'title') return;
    const { w, scale } = mod.draw.size();
    mod.draw.rect(w - 110 * scale, 20 * scale, 90 * scale, 30 * scale, 0x000000a0, 6 * scale);
    mod.draw.text(w - 100 * scale, 26 * scale, 18 * scale, 0xffffffff, seconds + ' s');
});
```

### The `mod` object (API 1)

| | |
|---|---|
| `mod.id`, `mod.settings` | your id; your settings' values by key |
| `mod.on(name, fn)` | `draw`, `key`, `text`, `wheel`, `net`, `connected`, `disconnected`, `settings`, `game` |
| `mod.every(seconds, fn)`, `mod.now()` | timers; the game's time in seconds (the only clock) |
| `mod.draw.rect(x, y, w, h, colour, radius)` | colours are `0xRRGGBBAA` |
| `mod.draw.text(x, y, size, colour, text)` | `x, y` is the top left; text is only ever text, no markup |
| `mod.draw.width(size, text)`, `.clip(x, y, w, h)`, `.size()` | `clip()` with nothing ends it; `size()` is `{w, h, scale}` |
| `mod.keyName(key)` | the name to show for a setting of type `key`, or for a key such as `page_up` |
| `mod.input.capture(on)` | the keyboard is yours: the game gets no keys. `false` when another mod has it |
| `mod.net.send(object)` | to the server, as `{"mod": your id, ...}`; at most 4 KB, 10 a second |
| `mod.game` | `{where, activity, player, inMenu}`; `where` is `title`, `select`, `orbit`, `loading` or `world` |
| `mod.join(session, invitation)` | as if the player had accepted that invitation |
| `mod.log(...)` | a line in the game's log |
| `mod.textbox({max})` | a one-line editor: `text`, `length`, `caret`, `before`, `selection`, `set`, `insert`, `clear`, `key(ev)` |

Events: `key` gets `{key, code, down, repeat, shift, ctrl, alt}` (`key` is a name such as `enter`, `a`, `f8`,
`page_up`; `code` is the SDL scancode), `text` gets the typed characters, `wheel` a number (up is positive),
`net` the server's object. Return `true` from `key`, `text` or `wheel` to keep it from the game.

A mod sees keys only while it holds the keyboard (`mod.input.capture(true)`), and the keys named by its own
settings of type `key`. It sees no text or wheel without the keyboard. F10 and Esc are the game's: a mod
never sees F10, and Esc (or leaving the window) gives the keyboard back before the mod hears an `escape`.
`mod.join` takes only the session and invitation the server has just sent your mod, once.

### Limits

32 MB of memory and 256 KB of stack. Aim for under 4 ms for each event: three events over 20 ms within a
minute, one over 100 ms (it is stopped there), or one error you did not catch, switches the mod off until the game is restarted.
Time counts when both the clock and the processor time used say so, so a busy PC or a slow disk is not held
against a mod. No `eval`, `Function`, `import`, files,
network, processes or `Date`. A file above 1 MB, a link that leads out of the folder, or a `mod.json` that is
not complete refuses the mod, with the reason in the log and on the F10 page. At most 64 mods.

### Trying a mod without the game

Build the host once (`make mods` in `native/`), then:

```sh
./build/mods/modrun ../mods/chat ../mods/chat/events.txt
```

It prints what the mod draws and sends. An events file has one event per line: `connect`, `disconnect`,
`net <json>`, `key <name> [down|up|shift|ctrl|alt]`, `text <characters>`, `wheel <number>`,
`where <place> [menu]`, `at <seconds>`, `frame [width height]`; `#` starts a comment. See
[chat/events.txt](chat/events.txt).

## For the games

[runtime/d1mod.h](runtime/d1mod.h) is the whole interface. Build `runtime/d1mod.c`, `runtime/d1mod_os.c` and
`runtime/third_party/quickjs-ng/quickjs-amalgam.c`. After changing `prelude.js` or `loader.js`, run
`runtime/gen_js.py` (a test fails when you forget).
