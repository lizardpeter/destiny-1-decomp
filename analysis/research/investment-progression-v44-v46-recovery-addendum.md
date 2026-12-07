# V44–V46 Recovery Addendum

## 324. Recovery provenance and evidence status

This is a regenerated recovery edition, not the original V46 byte stream. V43 remains the preserved baseline. The original V44–V46 downloadable files could not be recovered, but historical research summaries and surviving GitHub Actions logs were retrieved.

Evidence classifications:

- **ARCHIVED REPORT:** Findings reported during the original research.
- **ARCHIVED LOG VERIFIED:** Findings independently checked against surviving primary workflow logs.
- **UNRESOLVED:** Material not available or not established by the archived results.

The original V43 document is 10,820,167 bytes, with SHA-256 `d20dabb319c52a81edac5e1d22421cd8b2bbec3ace7c16bca4a4af43d5686cf7`.

## 325. V44: Retail compiled mission-script discovery

**Evidence: ARCHIVED REPORT**

The original November 28 research identified compiled mission-script fragments within retail Destiny 1 packages.

### Research coverage

| Metric | Reported result |
|---|---:|
| Package entries searched | 350,894 |
| Activity families | 60 |
| Successful research jobs | 59 |
| Selected material | 991 MB |
| Blocks examined | 501 MB |
| Script identifiers recovered | 13 |
| Function records recovered | 2 |
| Additional Cosmodrome script references | 8 |

The recovered fragments were consistent with a customized Lua 5.1 bytecode format, identified as format 14.

One Cosmodrome fragment contained:

- 13 types.
- 56 main-function instruction words.
- 16 child-function instruction words.
- Eight child functions.

This substantially improved the previous evidence boundary. The retail data contained genuine compiled script fragments, rather than exclusively declarative activity and encounter resources.

However, the discovered fragments were incomplete. No intact executable mission program or native gameplay validation was demonstrated during this pass.

The original V44 run identifiers and detailed byte-level tables have not been recovered.

## 326. V45: Historical revisions and instruction interpretation

**Evidence: ARCHIVED REPORT**

The subsequent investigation examined historical package revisions to determine whether earlier releases preserved more complete compiled script material.

| Metric | Reported result |
|---|---:|
| Historical package revisions examined | 10 |
| Physical blocks examined | 1,421 |
| Resolved child-function bindings | 8 |
| Additional Venus quest phases identified | 5 |

The investigation attributed the retail script residue to package revision 2. Later revisions reused the same underlying physical blocks, meaning the presence of the same fragment in multiple revisions did not constitute independent copies of a complete program.

The research also identified evidence of initialization behavior involving:

- Object creation.
- Script activation.
- Diagnostic output.
- Function binding.
- Raid-related utilities.
- Quest-phase organization.

Complete function bodies remained unavailable, and nine additional scans reportedly remained outstanding.

No native mission execution or virtual-machine parity test was established.

The original V45 run identifiers and complete byte-level evidence have not been recovered.

## 327. V46: December 2013 Xbox 360 alpha host-package research

**Evidence: ARCHIVED REPORT / ARCHIVED LOG VERIFIED**

V46 represented the principal breakthrough in the script investigation.

The original report described:

- 60 activity families investigated.
- 5.40 GB of blocks examined.
- 44/44 texture scans completed.
- 12/12 full scans completed.

These retail scan totals are historical reported results.

The most important discovery was a December 2013 Xbox 360 internal alpha host-only Venus package:

`360_hostonly_venus_0cdc_0.pkg`

Unlike the previously investigated retail fragments, this package contained substantially more complete compiled script structures.

### 327.1 Verified research provenance

The original research branch and a successful archived follow-up workflow were recovered.

Repository:

`lizardpeter/r2-runners`

Research branch:

`research/d1-oodle-activity-canary-20261127`

Research commit:

`0102f0441ce00b7a8c49ddb6942d368460539aaf`

Commit URL:

https://github.com/lizardpeter/r2-runners/commit/0102f0441ce00b7a8c49ddb6942d368460539aaf

Successful workflow:

https://github.com/lizardpeter/r2-runners/actions/runs/46119354299

Successful job:

https://github.com/lizardpeter/r2-runners/actions/runs/46119354299/job/140900199152

Workflow title:

D1 alpha host script prototype header field audit

Package SHA-256 reported by the archived workflow:

`c11d1e12ac873cd7d0c1b30a7ce3d072767965cb99a6b42387ff647b218fa6b0`

The archived workflow completed successfully on November 28, 2026.

The surviving primary job log was retrieved and examined during the recovery investigation.

### 327.2 Independently verified structural census

| Metric | Verified result |
|---|---:|
| Entries in reported scan | 66 |
| Reported entry bytes | 521,314 |
| Candidate script trees | 65 |
| Completely parsed candidate trees | 65 |
| Function prototypes | 814 |
| Instruction words | 30,274 |
| Root-function bindings | 502 |
| Complete parsed extent bytes | 469,243 |
| Unavailable entries | 18 |
| Failed physical blocks | 1 |
| Candidate parsing errors | 0 |

All 65 admitted script candidates were successfully traversed by the archived structural parser.

The 502 root-function bindings were independently recalculated by summing the binding counts from all 65 script-result records in the archived workflow log.

### 327.3 Verified script classification

The script census was independently grouped by source filename suffix.

| Suffix | Root trees | Prototypes | Instruction words | Root bindings |
|---|---:|---:|---:|---:|
| `.es` | 27 | 252 | 10,304 | 150 |
| `.bs` | 1 | 3 | 35 | 2 |
| `.esp` | 7 | 177 | 6,581 | 86 |
| `.esu` | 30 | 382 | 13,354 | 264 |
| **Total** | **65** | **814** | **30,274** | **502** |

These independently calculated totals match the original V46 research report.

### 327.4 Scope of recovered script structures

The archived results identified script categories associated with:

- Story activities.
- Strike activities.
- Encounter management.
- Enemy spawning.
- Ambient encounters.
- Loot-related systems.
- Mission progression.
- Raid-related utilities.
- Reusable script utilities.
- World-event management.

This establishes that the historical host-only package included compiled script structures covering considerably more than simple static activity descriptions.

The findings support the distinction between declarative activity-resource data and host-side scripted activity behavior.

However, successful structural parsing does not independently prove the complete semantics of every instruction, successful native execution, or compatibility with the retail PS4 01.33 executable.

### 327.5 Remaining package coverage limitations

The archived workflow reported a decode failure for physical block 2.

Eighteen entries were reported as unavailable.

Consequently, the successful 65/65 candidate-tree result must not be interpreted as successful recovery of every script in the original package or every script in Destiny 1.

The archived workflow successfully published a normalized research-metadata artifact.

Original artifact ID:

`15252982422`

The original V44–V46 cumulative Markdown documents themselves were not recovered.

## 328. Remaining evidence boundaries

The following issues remain unresolved:

1. The undecoded alpha package block.
2. The 18 unavailable entries.
3. Original package SHA-1 conventions.
4. Differences between December 2013 Xbox 360 alpha resources and PS4 retail 01.33 resources.
5. Complete recovery and verification of the retail script fragments.
6. Native virtual-machine execution and instruction-semantics validation.
7. Authoritative mission-completion and reward semantics.
8. Actual starter inventory and prologue reward provisioning.
9. Original authoritative dismantling loot-table payloads.
10. Detailed V44 and V45 research provenance.

The Xbox 360 alpha package originated from a different platform and development period than the retail PS4 executable. Its findings must therefore remain explicitly build-specific.

No original VM execution, native mission behavior, playable game validation, or authoritative retail reward equivalence was demonstrated by the archived workflow.

The V43 document remains the authoritative preserved baseline. This recovery addendum preserves the available V44–V46 historical findings and independently verified V46 aggregate results without presenting missing evidence as recovered fact.
