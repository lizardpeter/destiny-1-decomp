# SPDX-License-Identifier: GPL-2.0-or-later
"""What the bots' tools change in a body, done by the game's own thread between two frames (bodyops.c, compiled below).

  ops = BodyOps(act)         act: the brains' hook (actions.Actions), whose chain runs our page once per tick when it is armed
  ops.put(player, xyz)       its body there, standing still      ops.shift(player, dxyz)   moved by that much
  ops.speed_z(player, v)     its upward speed                    ops.reserve(player, floor, fill)  the held weapon's rounds
  ops.magazine(player, floor, fill, gun)  the rounds in the magazine of that gun, while it holds it
  ops.take(player, thing, part)  that weapon from the ground (a sword, carry.py): the request a console sends when Square was held long enough
  with ops.together(): ...   several in one tick, waited for once at the end

The game packs its memory while it runs, so a body can be somewhere else a
moment after its address was worked out, and its old place holds another one. Every put from outside took four writes; at the
Labyrinth's exit, with the next area loading, a body with no type (its first bytes 0) was taken out of the world and the game
ended at 0xCAC832. What is asked for here is looked up and written in one go by the thread that owns it."""
import contextlib, struct, time
import phantom

PUT, SHIFT, SPEED_Z, RESERVE, MAGAZINE, TAKE = 1, 2, 3, 4, 5, 6
SLOTS, FIRST, PER_KIND = 96, 0x100, 16
WHY = {1: 'no such player', 2: 'no body', 3: 'no weapon', 4: 'enough rounds', 5: 'no transform', 6: 'its physics are another body\'s',
       7: 'out of the world for now', 8: 'no rigid body', 9: 'its rigid body has no type or no world', 10: 'unknown order', 11: 'another gun in its hands',
       12: 'it is not there any more', 13: 'the game does not let it', 14: 'it has no action system'}
CODE = bytes.fromhex(
    '8d56ff488b8ff897680231c083fafd77498b87009868024885c9743c83f820753789f04863971898680225ff1f000048c1e0054801c8488b48084821ca4829d074188b502439'
    'f2ba00000000480f45c2c30f1f800000000031c0c30f1f440000554889e541574531ff41564189d6415541544c8da6000d000053488d9e000100004883e4e04881eca0000000'
    '48896e30eb13660f1f4400004883c3204c39e30f84cc020000833b0175ee4589f5498b8580ea73024885c00f8493020000488b50084885d20f84860200008b430883f80f0f87'
    '7a0200004869c0f02a00004c89ef488d8402440600008b0089c68944240ce80bffffff4885c00f8496020000448b53044183fa060f8403030000418d52fc83fa010f86870200'
    '00448b582c4183fbff0f8461020000498b85282269024885c00f8451020000498b85887b64024885c00f84410200004d8b8528226902418b85302269024589d94181e1ff1f00'
    '008944240c498b85887b64024a8d04888b30e88bfeffff4885c00f84820200008b482c4139cb0f85760200000fb6882002000084c90f85a5030000486388f0010000488bb080'
    '0100004885f60f847f03000085c90f88770300008b808801000039c10f8d6903000048c1e106488d440e20488b304885f60f8436030000488b064885c00f842a030000488b46'
    '104885c00f841d0300004183fa030f8423040000418d42ff83f8010f87070400008b44240c488d4c24604889df490fafc14c01c04c8d98ec000000488d90e00000004829c748'
    '29c1f30f10841730ffffff4183fa017508f30f100af30f5cc1f30f11841120ffffff4883c2044c39da75d7f30f108ec0010000f30f10442460f30f58c8f30f118ec0010000f3'
    '0f108ec4010000f30f10542464f30f58caf30f118ec4010000f30f109ec8010000f30f104c2468f30f58d9f30f119ec8010000f30f1098c0000000f30f58d8f30f1198c00000'
    '00f30f1098c4000000f30f58daf30f1198c4000000f30f1098c8000000f30f58d9f30f1198c8000000f30f1098e0000000f30f58c3f30f1180e0000000f30f1080e4000000f3'
    '0f58c2f30f1180e4000000f30f1080e8000000f30f58c1f30f1180e80000004183fa010f85c7000000c7863002000000000000c7863402000000000000c78638020000000000'
    '00e9a40000006690ba01000000b80300000089530c4883c3204183c7018943e04c39e30f8534fdffff488d65d84489f85b415c415d415e415f5dc30f1f440000ba05000000b8'
    '03000000ebc6ba02000000b803000000ebba8bb03c080000e855fcffff4885c00f846c0100008b531c39d6740885d20f858a01000031d24183fa040f95c2488d949090240000'
    '8b0285c00f8824010000f30f2c4b1039c80f8d17010000f30f2c4314890231d2b802000000e95cffffff6690ba06000000b803000000e94bffffff8b431c8b7310660fefc089'
    '442408e8defbffff0f2944246048c7442418000000000f294424700f298424800000000f298424900000000f294424200f294424300f294424400f294424504885c00f849100'
    '00008b402c8b4c240839c10f858200000089c889cec1e8050fb6c0498d848558fe67028b000fa3c873698b7c240c488d4c2418baffffffff498d85906cbd00ffd084c00f845a'
    '0100008b7c240c498d856059bd00ffd089c783f8ff7411498d85f09abc00ffd084c00f850a0100000fb65424180fb64424190fb74c2418894b1484d2757884c00f8417010000'
    'c644240c04eb6eba0c000000b803000000e958feffffba04000000b803000000e949feffffba09000000b803000000e93afeffffba03000000b803000000e92bfeffffba0800'
    '0000b803000000e91cfeffffba07000000b803000000e90dfeffffba0b000000b803000000e9fefdffffc644240c038b7b08498d8530d96e00ffd089c783f8ff0f84bb000000'
    '488d4c2460498d85305d3b0048890c244889ceffd084c00f849e0000008b442408c644242026488d542414488d742420488b3c244981c510363500894424240fb644240c8844'
    '2428498b85d8f265018b008944241441ffd5894318e91afeffff498d854074bd0031d28b7c240c31c9be03000000ffd00fb65424180fb644241909c288542418e9d5feffffba'
    '0d000000b803000000e948fdffffba0a000000b803000000e939fdfffff30f104310f30f118638020000e9bffdffffba0e000000b803000000e918fdffff')
ENTRY = 0x60


class BodyOps:
    def __init__(self, game, target):
        """Code and a page in the game. `target`: where the hook's chain goes on (an address); the chain comes in at self.cave."""
        self.p, self.base = game.p, game.base
        self.data = self.p.alloc(0x1000)
        code = self.p.alloc(0x1000, code=True)
        if not self.data or not code:
            raise OSError('no memory in the game')
        self.cave = code + 0x800
        self.p.write(code, CODE)
        self.p.write(self.cave, phantom._cave(self.data, target, 0))
        # once, when armed: bodyops(0, the page, the game's base)
        self.p.write(self.data, struct.pack('<BxxxIIxxxxQQI', 0, 0, 0, code + ENTRY, self.data, self.base & 0xFFFFFFFF))
        self.live, self.held, self.last, self.failed, self.done = False, None, {}, {}, 0

    def _arm(self):
        if self.p.read(self.data, 1)[0] in (0, 3):
            self.p.write(self.data, b'\x01')

    def post(self, what, player, *v, gun=0):
        """Asked for, not waited for. One of a kind per player: a newer one takes the place of one that has not run."""
        if not self.live or not 0 <= player < PER_KIND:
            raise OSError('the brains\' hook is not in')
        slot = (what - 1) * PER_KIND + player
        a = self.data + FIRST + 32 * slot
        self.p.write(a, b'\0' * 4)
        self.p.write(a + 4, struct.pack('<IIi3fI', what, player, 0, *(list(v) + [0.0] * 3)[:3], gun & 0xFFFFFFFF))
        self.p.write(a, b'\x01')
        self._arm()
        return slot

    def settle(self, slots, timeout=0.12):
        """{slot: why not (0 = done)}; what did not run in time is taken back."""
        out, end = {}, time.time() + timeout
        left = list(dict.fromkeys(slots))
        while left:
            for s in list(left):
                state, _, _, why = struct.unpack('<IIIi', self.p.read(self.data + FIRST + 32 * s, 16))
                if state in (2, 3):
                    out[s] = why
                    left.remove(s)
            if not left:
                break
            if time.time() > end:
                for s in left:
                    self.p.write(self.data + FIRST + 32 * s, b'\0' * 4)
                    out[s] = -1
                break
            self._arm()
            time.sleep(0.002)
        for s, why in out.items():
            if why:
                w = 'the game did not run it in time' if why < 0 else WHY.get(why, why)
                self.failed[w] = self.failed.get(w, 0) + 1
            else:
                self.done += 1
        return out

    @contextlib.contextmanager
    def together(self):
        self.held = []
        try:
            yield self
        finally:
            slots, self.held = self.held, None
            self.last = {s % PER_KIND: why for s, why in self.settle(slots).items()}        # {player: why not (0: done)}

    def _do(self, what, player, *v):
        s = self.post(what, player, *v)
        if self.held is not None:
            self.held.append(s)
            return True
        why = self.settle([s])[s]
        if why:
            raise OSError('the game did not run it in time' if why < 0 else WHY.get(why, str(why)))
        return True

    def put(self, player, at):
        return self._do(PUT, player, *[float(x) for x in at[:3]])

    def shift(self, player, by):
        return self._do(SHIFT, player, *[float(x) for x in by[:3]])

    def speed_z(self, player, v):
        self.post(SPEED_Z, player, float(v))              # (45 times a second for a moment: not waited for)

    def reserve(self, player, floor, fill):
        self.post(RESERVE, player, float(floor), float(fill))

    def magazine(self, player, floor, fill, gun):
        self.post(MAGAZINE, player, float(floor), float(fill), gun=gun)


    def take(self, player, thing, part, timeout=0.12):
        """Player asks for the weapon that lies there -> (why not or 0, what the game said about it, what the request returned).

        Read in the executable: the game looks for things to pick up only for the player at the screen (0x3D01D0 stops at
        bit 0 of +0x40 in his row of 0x2689580: yours 3, the bots' 2), so a bot beside a sword never had a prompt. What follows a held
        Square is the same for everybody: may he have it (0xBD6C90), and "weapon_pickup" (0x26) asked of his unit's action system."""
        if not self.live or not 0 <= player < PER_KIND:
            raise OSError('the brains\' hook is not in')
        slot = (TAKE - 1) * PER_KIND + player
        a = self.data + FIRST + 32 * slot
        self.p.write(a, b'\0' * 4)
        self.p.write(a + 4, struct.pack('<IIiIIII', TAKE, player, 0, part & 0xFFFFFFFF, 0, 0, thing & 0xFFFFFFFF))
        self.p.write(a, b'\x01')
        self._arm()
        why = self.settle([slot], timeout)[slot]
        said, got = struct.unpack('<II', self.p.read(a + 0x14, 8))
        return why, said, got


def of(game):
    """The running hook's, or None (a tool used by hand, without the brains)."""
    ops = getattr(game, 'body_ops', None)
    return ops if ops is not None and ops.live else None
