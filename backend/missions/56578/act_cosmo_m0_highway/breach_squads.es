# A Guardian Rises, the Breach: where each squad fights. Ours: D1 Reimagined's scripts place these
# squads and say nothing of their tasks, and a squad without a task stays where it spawned.
#
# The tasks are the Breach objective's own (analysis/ps4-0133/worlds/objectives.tsv, 0xfc0e45a3/3/20),
# their names recovered from their hashes. Which squad has which is read off the names:
# `sq_fallen_garage_exit` and `garage_exit`; the drop-down squads by their last letter. No task fits
# `1c`, `2`, `bridge`, `dropdown_e` and `sniper` by name: they have none here.
@activity_bundle(0xfc0e45a3)
squad sq_fallen_first_vandal
squad sq_fallen_bouncedown_a
squad sq_fallen_wall_l_a
squad sq_fallen_floor_a
squad sq_fallen_floor_b
squad sq_fallen_wall_r_b
squad sq_fallen_wall_l_b
squad sq_fallen_bouncedown_c
squad sq_fallen_dropdown_c
squad sq_fallen_wall_l_c
squad sq_fallen_floor_c
squad sq_fallen_dropdown_f
squad sq_fallen_floor_f
squad sq_fallen_wall_r_f
squad sq_fallen_dropdown_g
squad sq_fallen_wall_l_g
squad sq_fallen_h
squad sq_fallen_garage_obj
squad sq_fallen_garage_melee
squad sq_fallen_garage_vandals_2
squad sq_fallen_garage_vandals_3
squad sq_fallen_garage_exit

def give(squads, task):
    for sq in squads:
        sq.set_task(task)

@startup()
script sc_breach_tasks():
    sq_fallen_first_vandal.set_task("first_vandal")
    give([sq_fallen_bouncedown_a, sq_fallen_wall_l_a, sq_fallen_floor_a], "drop_downs_a")
    give([sq_fallen_floor_b, sq_fallen_wall_r_b, sq_fallen_wall_l_b], "drop_downs_b")
    give([sq_fallen_bouncedown_c, sq_fallen_dropdown_c, sq_fallen_wall_l_c, sq_fallen_floor_c], "drop_downs_c")
    give([sq_fallen_dropdown_f, sq_fallen_floor_f, sq_fallen_wall_r_f], "drop_downs_f")
    give([sq_fallen_dropdown_g, sq_fallen_wall_l_g], "drop_downs_g")
    sq_fallen_h.set_task("drop_downs_h")
    sq_fallen_garage_obj.set_task("garage_obj")
    sq_fallen_garage_melee.set_task("garage_melee")
    give([sq_fallen_garage_vandals_2, sq_fallen_garage_vandals_3], "garage_vandals")
    sq_fallen_garage_exit.set_task("garage_exit")
