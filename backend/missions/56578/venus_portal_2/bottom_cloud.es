# Winter's Run, the Thieves' Den: the cloud below. Ours. D1 Reimagined's script waits for this squad's named member to
# be seen and to die, but places the squad nowhere, so the strike would wait there for good. Their script of the
# strike's later version (venus_portal_2_redux) places it once the hydra and the second anchor are dead: so does this.
@activity_bundle("enc_thieves_den_portal2")
player_trigger pt_bottom_hydra
squad sq_bottom_hydra
squad sq_bottom_anchor02
squad sq_bottom_cloud

# Dead, and not merely not there yet: a squad nobody has placed has nobody alive either.
def fell(sq):
    return sq.was_reported_alive() and sq.alive_count() == 0

@startup()
script sc_bottom_cloud():
    sleep_until(pt_bottom_hydra.is_triggered())
    sleep_until(fell(sq_bottom_hydra) and fell(sq_bottom_anchor02))
    sq_bottom_cloud.place()
