"""Umbra's frustum query against the originals (native replay, replay.py), and the enhanced override of the
query, which tests eight objects at a time (P0149).

The query runs whole, with the library's own functions around its loop, on made-up scenes of 0 to 400 objects: the
objects found, their order, their count, what it returns and the library's memory must be the same. The box test is
compared on its own too, with any number of planes. A third of the cases have NaN, infinities and denormals.
"""
import ctypes as C
import sys

import replay

FUNCTIONS = [("ps4-0133", "00f52c30", "query_frustum"), ("ps4-0133", "01220cc0", "box_visible")]
FILE = "external_libraries/umbra/frustum_query.cpp"
CASES = 40000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("frustum_query_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        for f in (lib.probe_boxes, lib.probe_queries):
            f.restype, f.argtypes = C.c_uint64, [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot):
            lib.probe_imports()
            for f, what in ((lib.probe_boxes, "boxes let through"), (lib.probe_queries, "objects found")):
                hits = C.c_uint64()
                if bad := f(149, CASES, C.byref(hits)):
                    raise AssertionError(f"case {bad - 1}: " + lib.probe_report().decode())
                if hits.value < CASES // 4:
                    raise AssertionError(f"only {hits.value} {what}")
                print(f"{CASES} cases identical, {hits.value} {what}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
