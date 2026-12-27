<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

# Item maker

Put your own guns, armor, sparrows and shaders together from what the game already has: the look of another gun, other colors, any perks in any
mix (exotic ones too, the same one twice if you like) and other stats. A sparrow can become any other sparrow, in the colors and
with the perks you like. A shader is mixed color by color from other shaders and armor.

It is a **mod**: your items count in the game only after you switch **Your items in the game** on at the top of its page. Off
(the start) the game shows the originals, and you can still build. The switch works while you play. **This PC** only.

> **Early.** What it writes is tested against the server's code. Seen in the running game so far: a made gun with its extra perks,
> and a Fallen Pike in place of the sparrow. What is open is listed under "Not seen in the game yet".

## Start

1. Start the game with **This PC** servers, or leave it off if you only want to change what you already have.
2. In the item manager (the launcher's **Items** button) press **Item maker**, or start **item-maker.bat** here
   (Linux, macOS: `./item-maker.sh`). The page is at http://127.0.0.1:8779.
3. The first start reads the perks out of your own copy of the game, which took about ten
   minutes with release 0.1.38. After that it takes seconds.
4. Pick one of your items, or **New gun** / **New armor** / **New sparrow** / **New shader**. Choose a look, colors and perks, and press **Save**.

With the switch on, a change to an item you wear shows at once. **Back to the original** takes everything off again. **Share** gives a short text
that somebody else can paste under **Open shared**; it holds numbers and names, no game files and nothing about you.

It works with the project it lies in, a checkout or an installed release. To use it with another one, set `D1_ITEM_MAKER_APP`
to its folder, or write it into `mod.json` as `"app"`.

## What it needs

A server that knows `D1_CUSTOM_ITEMS` (`ps4/d1-server/crates/d1-responder/src/custom_items.rs`); the full-game profile turns it on. The
page says so when the server is older. The client is not touched, so it does not matter which one is played with (other vehicles are the exception, below).
On hosted servers there is no such file, so nothing is changed there.

## Another vehicle instead of your sparrow

While you are in a world, **Instead of your sparrow** lists the other vehicles the game has loaded there. Pick one and call your sparrow: it comes in its
place. Leave its area and your sparrow comes again; go back and the pick counts again. Closing the item maker (also its
window) puts your sparrow back. If it could not, pick your own sparrow on the page or restart the game. While any connection to
a server runs on this PC (`d1-relay`), nothing is written into the game.

The server cannot do this, so the page changes one number in the running game, on this PC only, and no code (`vehicles.py`). It offers only vehicles that are loaded
at that moment and have the part the game needs to call one, because the game does not check and would crash. Dropships are vehicles to the game too; what lacks a
fifth or more of a sparrow's parts is left out. It goes in the way the bots do (`lab/crucible-bots/bodylab/guest.py`):
Windows, Linux (which may first want to be told that one program may look into another) and macOS (needs root; never run), the emulator and the native client. It
does not work while another mod that hangs itself into the game is on and that file does not know it.

## How it works

The Guardian in the world is built from two objects that the server fills: for every worn item its model, its colors, the perks that
count and a gun's stats. The server normally takes all of that from the item's own definition. `custom-items.json`, in the player store's folder, says
by instance id what is different, and the server writes it last, over what the definitions gave, while the file says `"on": true`.

- A **look** is an art arrangement of the game. Only guns of the same type and armor of the same place that fits the class are offered.
- **Colors** are the game's own dyes. A gun has two; a shader's first two go there, which is our choice and not something the game does.
  A sparrow has one, and a shader's first goes there.
- A **sparrow**'s look is its object record: the body and the way it drives are one thing in the game, so they change together. The server takes only
  records that a sparrow of the game has (the game crashes on any other) and only for the item in the sparrow's place.
- A **shader** has three colors. Each can be taken from any shader or armor piece. The server puts them on the worn armor like the original's, and a
  color an armor piece keeps to itself stays.
- A **perk** is every named step of a talent grid, read out of the player's packages with `tools/item_manager/rebuild_perks.py`. Perks of guns count for
  the gun in hand, perks of armor for the Guardian. A gun can carry both.
- **Stats** go from 0 to the largest value any gun of the game has.

| File | |
|---|---|
| `item_maker.py` | the page's server; gives items and tells the server through `tools/item_manager` |
| `catalogue.py` | what there is to choose from |
| `making.py` | checks a pick and turns it into the server's entry; sharing |
| `vehicles.py` | another vehicle instead of the sparrow, in the running game |
| `web/` | the page |

## Limits

- The item's page in the menu still shows the original: name, perks and picture. Only what happens in the world changes.
- There are 16 places for a gun's perks and 32 for the Guardian's, together with the ones the items already have. What does not fit is left out.
- No new models or pictures. Colors are the game's own; a color of your own is not possible this way.
- A sparrow's speed, boost, handling and health are part of its object in the game's files. The server does not send them, so there are no sliders for
  them: pick another sparrow to change how yours drives. Another vehicle is only possible where the game has it loaded.
- With hosted servers or friends, whoever does not use your server sees the original.

## Not seen in the game yet

- Every perk was made for the items that have it. Whether, say, a rocket launcher's perk does something on a scout rifle is up to the game.
- Whether the same perk or jump change twice counts twice.
- Shader colors on a gun or a sparrow.
- Another sparrow's body and driving, and whether a perk of a sparrow does anything when it is added this way.
- A shader of your own.
- Any other vehicle than the Fallen Pike. The Pike was called in place of a sparrow in a Cosmodrome patrol (56578, emulator, Windows).
- Linux, macOS and `native/`: nobody has tried them.
