# quickjs-ng 0.19.0

The script engine of the mod runtime ([quickjs-ng](https://github.com/quickjs-ng/quickjs), MIT, see
`LICENSE`), with three small changes of ours, marked `d1mod:` in the source. Only the engine is built: the amalgam's optional `std`/`os` library stays off
(`QJS_BUILD_LIBC` is not defined).

Source: the project's official release
<https://github.com/quickjs-ng/quickjs/releases/download/v0.19.0/quickjs-amalgam.zip>, SHA-256
`755a7a2f1c432402e31d7b7e903be09ce30d73a3be6ed4c9f219e1c0621946c7`.
`LICENSE` is the file of that tag.

| File | SHA-256 |
|---|---|
| `quickjs-amalgam.c` | `9eca052b19b2400a43c894617074ffc2a5d99bf2d8bf4301c88ea260e5e5ddeb` |
| `quickjs.h` | `4776d697ac12b4ce8e6568c7f7a234dd9028d003e0ec7e610af1dec2d501a82f` |
| `LICENSE` | `96f73f9d2a16c21a36b418f06073be26e7d6d5e7c1bc99756b21a4f2c74ef171` |

The changes: the clock is looked at again after every built-in call (`js_call_c_function`) and inside
`Array.prototype.join`, so slow built-ins are stopped too; and (`__js_poll_interrupts`) once the interrupt handler has asked to stop, every later poll asks
again. Without it a script that starts promises in a loop turns each stop into a rejection and never ends.

To update: keep those changes, replace the three files from a newer release, update this page and `THIRD_PARTY.md`, run
`make check` in `native/`.
