#pragma once
// The console's errno numbers (FreeBSD's) for host error conditions: what the game's C library, the
// console kernel and FIOS number them as. EIO for a condition with no number of its own.
#include <cstdint>
#include <system_error>
#include <utility>

namespace d1::pc_io {
inline int32_t freebsd_errno(const std::error_code& ec) {
    if (!ec) return 0;
    using E = std::errc;
    static constexpr std::pair<E, int32_t> kNumbers[] = {
        {E::operation_not_permitted, 1}, {E::no_such_file_or_directory, 2}, {E::io_error, 5},
        {E::bad_file_descriptor, 9}, {E::not_enough_memory, 12}, {E::permission_denied, 13},
        {E::bad_address, 14}, {E::device_or_resource_busy, 16}, {E::file_exists, 17}, {E::no_such_device, 19},
        {E::not_a_directory, 20}, {E::is_a_directory, 21}, {E::invalid_argument, 22},
        {E::too_many_files_open, 24}, {E::file_too_large, 27}, {E::no_space_on_device, 28},
        {E::read_only_file_system, 30}, {E::result_out_of_range, 34}, {E::resource_unavailable_try_again, 35},
        {E::operation_not_supported, 45}, {E::timed_out, 60}, {E::filename_too_long, 63},
        {E::directory_not_empty, 66}, {E::operation_canceled, 85}};
    for (const auto& [e, n] : kNumbers)
        if (ec == e) return n;
    return 5;
}
}  // namespace d1::pc_io
