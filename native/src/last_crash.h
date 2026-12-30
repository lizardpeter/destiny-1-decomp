#pragma once
// What Windows wrote down about crashes of this program and of the graphics driver (last_crash.cpp).
#include <string>
#include <vector>

namespace d1 {

// From an event's XML: the text of its <Data> elements, in order, and an attribute's value ("" when there is none).
std::vector<std::string> event_data(const std::string& xml);
std::string event_attribute(const std::string& xml, const std::string& element, const std::string& attribute);

// Into the log, on a thread of its own: the last days' crashes and hangs of this program, and the driver's resets. Some ends
// never reach the crash handler (a corrupted stack or heap, a driver that ends the process), and only Windows knows them.
void log_last_crashes();

}  // namespace d1
