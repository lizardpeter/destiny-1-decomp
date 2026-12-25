// The stats overlay (F3, or the overlay setting): numbers from the running game over the shown frame.
#pragma once
namespace d1::stats_overlay {
void start();   // on if the setting says so
void toggle();
void show(bool on);
bool shown();
}
