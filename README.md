# ptstate-study-results

Results of the experimental study of per-thread state in C++ across threading APIs and implementations: the
runs that the paper reports. The code that produced them, the analysis, and the tables and figures of the
paper are in the repository [ptstate-study](https://github.com/DanielLangr/ptstate-study); this repository
holds only the runs. Matching states of the two repositories carry the same tag.

## Use

In a clone of `ptstate-study`, fetch this repository into `results/` and regenerate the tables, figures, and
the check of all findings:

```bash
tools/fetch-results.sh
```

```bash
analysis/make.sh
```

The layout of a run and its `meta.yaml` are described in `tools/README.md` of `ptstate-study` ("Output of a
run"); the layout of the evaluation with coding agents (E10) in `agent-eval/harness/README.md` there.

## Content

The newest complete run of each experiment E0–E9 on each of the two machines, three earlier runs of E9, and
the main campaign and the first pilot of E10:

| Experiment | `fitdlhp` | `dlexpertbook` |
|------------|-----------|----------------|
| E0 | `e0/2026-12-06-fitdlhp` | `e0/2026-12-05-dlexpertbook-2` |
| E1 | `e1/2026-12-07-fitdlhp-2` | `e1/2026-12-07-dlexpertbook-2` |
| E2 | `e2/2026-12-06-fitdlhp` | `e2/2026-12-05-dlexpertbook-2` |
| E3 | `e3/2026-12-06-fitdlhp` | `e3/2026-12-05-dlexpertbook-2` |
| E4 | `e4/2026-12-06-fitdlhp` | `e4/2026-12-05-dlexpertbook-3` |
| E5 | `e5/2026-12-07-fitdlhp-2` | `e5/2026-12-07-dlexpertbook-2` |
| E6 | `e6/2026-12-07-fitdlhp` | `e6/2026-12-07-dlexpertbook` |
| E7 | `e7/2026-12-06-fitdlhp` | `e7/2026-12-05-dlexpertbook-2` |
| E8 | `e8/2026-12-06-fitdlhp` | `e8/2026-12-05-dlexpertbook-2` |
| E9 | `e9/2026-12-06-fitdlhp-3` (also `-fitdlhp`, `-fitdlhp-2`, see below) | `e9/2026-12-06-dlexpertbook` |
| E10 | `e10/2026-12-10-fitdlhp-sonnet`, `-real`, `-qwen` | first pilot: `e10/2026-12-08-dlexpertbook-pilot-sonnet`, `-pilot-qwen` |

The first pilot of E10 preceded the main campaign with earlier versions of the tasks (`agent-eval/README.md` of
`ptstate-study`); the paper reports its outcome, and `analysis/e10.py` reads it (`e10_pilot.csv`). Its model
of the second configuration ran on the computing cluster, reached from the laptop through an SSH tunnel.

Not included: the later pilots of E10 and the superseded runs of E0–E9, which the paper does not use. They are
kept in the private development repository of the study.

For the runs of E10 on the real codes (SU3lib, u3lib), the copies of the third-party code that the agent worked
on are not included; the change of each run is in its `diff.patch`.

## Machines

| Machine        | Description                                                                                  |
|----------------|----------------------------------------------------------------------------------------------|
| `fitdlhp`      | Workstation: Intel Core i9-10900X (10 cores, hyper-threading disabled), 32 GB, Ubuntu 24.04 (Linux 6.8), rootless Podman 4.9. No other load; E9 runs in the benchmark mode of the machine (`tools/host/bench-mode`: turbo off, fixed frequency of 3.7 GHz, periodic maintenance services stopped). |
| `dlexpertbook` | Laptop: Intel Core Ultra 7 356H (16 logical CPUs), Linux 6.18 under WSL2, `wslc` 3.0. Times measured here are preliminary. |

`fitdlhp` is the *primary* machine: the tables in `analysis/out/` of `ptstate-study` and the numbers of the
paper come from its runs. The runs of the laptop serve to tell the outcomes that depend on the number of CPUs
or on timing from those that do not: the findings registry is checked against the runs of both machines
(`analysis/out-dlexpertbook/`).

E9 was run three times on `fitdlhp`, and only the last run is used (`bench/README.md` of `ptstate-study` has
the details):

- `e9/2026-12-06-fitdlhp` measured every configuration in a single process and with per-thread states that
  were not aligned like the baseline;
- `e9/2026-12-06-fitdlhp-2` used 10 processes and aligned states, but the positions of the heap and of the
  stack within a page, which are the same in every process of a binary, still decided the time of some
  configurations;
- `e9/2026-12-06-fitdlhp-3` shifts both randomly in every process, uses 20 processes, takes the median over
  the threads, and measures the global variable in one thread only.

The run of E9 on the laptop used an earlier version of the benchmark as well; its times are not used.

## Recorded commits

Every run records the commit of the code that produced it (`git_commit` in `meta.yaml`, and in `run.json` of
each run of E10). These commits belong to the private development history of the study; the public repository
`ptstate-study` starts with the state at publication. The sources were compared, for every run here, at its
recorded commit and in the published state:

- E0–E8: the matrix files, the libraries, the programs, and the probe are identical. The differences are in
  shared parts that do not change what a run executes or how it is judged: the label with the name of the
  repository in three container images; a correction of the checker (`tools/check.py`: lost blocks of
  unloaded libraries are attributed to the study), whose effect on the stored runs was applied with
  `tools/recheck.sh` without rerunning them, so the `processed/` files here are those of the published
  checker; and, for the runs of the laptop of 2026-12-05, the later run tooling (rootless Podman, the benchmark
  mode of the machine, more metadata in `meta.yaml`).
- E9: the final run `e9/2026-12-06-fitdlhp-3` used the published benchmark; the earlier runs used the earlier
  versions described above.
- E10: for the main campaign, only documentation differs. The first pilot used earlier versions of the
  tasks, the harness, and the grader, as described in `agent-eval/README.md` of `ptstate-study`.

## Account names

The transcripts of the main campaign of E10 and the owners of the members of the `raw.tar.xz` archives show the
account `ptstudy` of the workstation, which ran the experiments. The Qwen part of the first pilot of E10 records
the home directory of the author on the laptop (once, in `campaign.log`), the SSH alias of the cluster (once,
in `meta.yaml`), and the private network address of its GPU node (in `gateway.log` and `meta.yaml`). No other
personal details are recorded.

## License

The results are licensed under the Creative Commons Attribution 4.0 International License
([CC BY 4.0](LICENSE)); to give credit, cite as described in the README of `ptstate-study` ("Publication and
citing"). The `diff.patch` files of the runs of E10 on the real codes contain excerpts of SU3lib (BSD 2-Clause
License) and u3lib (MIT License) as the context of the changes; these excerpts remain under their own
licenses, whose texts are in `agent-eval/real/` of `ptstate-study`.
