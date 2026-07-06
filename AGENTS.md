# Xray-Monolith

This project is a fork of game engine Xray that powers legendary game series
"S.T.A.L.K.E.R.". In this fork it has seen it's fair share of modernization,
but the effort keep on going.

## Guidelines

* Every task has to be managed via Linear MCP.
* All work has to be planned. And it has to be planned thoroughly.
  Every big task needs to be turned into an epic and broken down into subtasks,
        that are tracked within new epic.
  Every big subtask needs to be broken down into more subtasks that are tracked
        within that big subtask.
  Every task needs to be prioritized. Feel free to scope out to evaluate needed
        priority properly.
* Use subagents proactively.
  Use them to split work within tasks, to multi-task, to review work done
    by subagents, to plan or update tasks, etc.
* Figure out workflows for iteration.
  Every piece of work needs some sort of validation, like unit tests,
    automated game testing with screenshots, etc.

## Info

* You can find an installation of Stalker Anomaly
    (merged version of all 3 games, works with latest upstream
    version of this engine) at `/extra/Games/Anomaly/`.
    Avoid modifying it, copy entire game if testing with modified files is needed
    It's okay to keep a single copy of the gamedir purely for testing purposes.
    Avoid keeping too many copies of the gamedir (17 GB).
* For CMake MinGW smoke tests, use the staged Call of Pripyat runtime root
    produced by the `xray_stage_cop_smoke_root` target. Configure it with
    `-DXRAY_COP_ROOT=/extra/SteamLibrary/steamapps/common/Stalker Call of Pripyat`
    and leave the default `XRAY_SMOKE_ROOT` under `_build/runtime/cop-smoke`
    unless the task requires another disposable path. The Steam install is a
    read-only source for this workflow and must not be used as the smoke output.
    If working on fixing errors, do not moify gamedir, besides copying built exes to it.
