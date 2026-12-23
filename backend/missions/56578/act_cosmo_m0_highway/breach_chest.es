# A Guardian Rises, the Breach: the chest on the way to the garage. Ours: D1 Reimagined's scripts
# (third_party) leave it out. Opened, it sends the incident 1131 (tutorial_weapon_special), and the host
# gives the class's special weapon (backend/src/loot.rs).
@activity_bundle(0xfc0e45a3)
object o_chest_primary_weapon

@startup()
script sc_breach_chest():
    o_chest_primary_weapon.create()
