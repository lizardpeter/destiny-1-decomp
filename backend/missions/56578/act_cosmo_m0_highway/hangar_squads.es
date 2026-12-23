# A Guardian Rises, the hangar: where each squad fights and how many it has. Ours, as breach_squads.es
# (the tasks of 0x062dd95d/3/4).
#
# The live host's values, as D1 Reimagined read them from its capture (F46, their row encoder):
# `init_b` has task 1, `fallen_1` task 7 and three bodies, `fallen_2` task 5 and one and two bodies.
# `initial_room` and `gating` are matched by name. The three on the ship have none here.
@activity_bundle(0x062dd95d)
squad sq_m0_fallen_init
squad sq_m0_fallen_init_b
squad sq_m0_fallen_gating
squad sq_m0_fallen_1
squad sq_m0_fallen_2

@startup()
script sc_hangar_tasks():
    sq_m0_fallen_init.set_task("initial_room")
    sq_m0_fallen_init_b.set_task("initial_room_b")
    sq_m0_fallen_gating.set_task("gating")
    sq_m0_fallen_1.set_member_counts([3])
    sq_m0_fallen_1.set_task("front")
    sq_m0_fallen_2.set_member_counts([1, 2])
    sq_m0_fallen_2.set_task("task_1")
