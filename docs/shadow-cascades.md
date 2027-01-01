# The sun's shadow cascades

Up to four maps of 1536x1536, each for a part of the camera's view. Names are made up. `00892xxx` makes them, `0088ca60` copies them for
the frame (`SunCascade`, 0x1c0 bytes: the matrix, the part of the view it shades, what may cast into it).

## What a frame draws

Earth patrol, field of view 105, one frame recorded at the draw calls: 13,673 draws and 7.1 million triangles.

| Map | Draws | Triangles |
|---|---:|---:|
| nearest cascade | 195 | 0.19 M |
| second | 500 | 0.48 M |
| third | 3,492 | 1.97 M |
| fourth | 3,993 | 2.22 M |
| lights' maps (1024x1024, 2) | 1,670 | 0.38 M |
| all else | 3,823 | 1.90 M |

A map has 2.36 million pixels: most of the far ones' triangles are smaller than one. 3,382 of the fourth's draws are in the third too.

## Where a cascade begins (P0235)

Static clusters are tested against the cascade's planes by `00832c10`: a caster must enter the cascade's part of the view on its
shadow's way. `008926b0` moves the camera's near plane by the depth the cascade begins at, but with the wrong sign: the fourth, which
begins at 142 m, took casters whose shadow ends up to 150 m behind the camera. What is shaded with a cascade (surfaces by the depth
bounds of `00830d10`, the light in the air by ranges made from the same box) lies in its box, so the override puts the plane at the
box's nearest corner.

| | Begins at | The engine's plane | The override's |
|---|---:|---:|---:|
| second | 10.5 m | -11.1 m | 10.5 m |
| third | 30.5 m | -31.9 m | 30.7 m |
| fourth | 142 m | -149.8 m | 144 m |

It saves little: 1% of the shadow draws in ten views of the patrol, the picture the same. Most casters are objects tested against the
map's own six planes only, and a shadow goes on for ever, under the ground too: with the sun behind the camera what is near still counts.
Ending shadows at the lowest ground in view saved 5 to 10% of the clusters on paper; not done.

`tests/replay/verify_sun_cascades.py`: the copy against the original, and for 20,000 cameras that the plane never cuts into what the
cascade shades.
