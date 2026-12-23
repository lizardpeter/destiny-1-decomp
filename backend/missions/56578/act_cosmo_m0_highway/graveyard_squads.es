# A Guardian Rises, the graveyard: where each squad fights. Ours, as breach_squads.es: the tasks of
# 0x9243dffb/3/3, matched to the squads by name.
@activity_bundle(0x9243dffb)
squad sq_fallen_m0_drop_1
squad sq_fallen_m0_drop_2
squad sq_fallen_m0_drop_2_b
squad sq_fallen_m0_exit_shanks
squad sq_fallen_m0_sniper

@startup()
script sc_graveyard_tasks():
    sq_fallen_m0_drop_1.set_task("drop_1")
    sq_fallen_m0_drop_2.set_task("drop_2")
    sq_fallen_m0_drop_2_b.set_task("drop_2_b")
    sq_fallen_m0_exit_shanks.set_task("exit_shanks")
    sq_fallen_m0_sniper.set_task("sniper")
