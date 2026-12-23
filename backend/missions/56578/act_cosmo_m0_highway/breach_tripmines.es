# A Guardian Rises, the Breach: the mines of the corridor behind the container hall, whose beams light
# up as the player comes. Ours: D1 Reimagined's scripts (third_party) leave them out. The trigger, the
# seven objects and the 0.2 s between them are what a live host sent (their
# notes/ps4-56578-agr-audit-2026-11-07.md).
@activity_bundle(0xfc0e45a3)
object o_fallen_tripwire_1
object o_fallen_tripwire_2
object o_fallen_tripwire_3
object o_fallen_tripwire_4
object o_fallen_tripwire_5
object o_fallen_tripwire_6
object o_fallen_tripwire_7
player_trigger pt_tripmines

@startup()
script sc_breach_tripmines():
    mines = [o_fallen_tripwire_1, o_fallen_tripwire_2, o_fallen_tripwire_3, o_fallen_tripwire_4, o_fallen_tripwire_5, o_fallen_tripwire_6, o_fallen_tripwire_7]
    for o in mines:
        o.create()
        # at rest, as the live host made them (in the game here the beams are lit all the same)
        o.snap_device_position(0)
    sleep_until(pt_tripmines.is_triggered())
    for o in mines:
        o.set_device_position(1)
        sleep(0.2)
