# The Claude plug-in is a folder of the repository

People add plug-ins on claude.ai, which copies a folder out of a repository, runs nothing, and syncs it to Claude Code on their computers. The `command` source of ADR 0005 failed the validation there. The finished plug-in is therefore `ConfigCheck/claude-plugin`, and the marketplace entry names that path.

A copied folder does not know where the equalizer is installed. It carries `programs/eqapo-xt.exe`, which looks the installation up in the registry and starts the installed `ConfigCheck.exe` with its own arguments, input and output. The check, and the command reference that `eqapo-xt.exe reference` prints, still come from the version that plays, which was the point of ADR 0005.

## Considered options

- **A repository of its own**, like the maintainer's other plug-ins. Using the equalizer would then need something from outside the equalizer. A test on claude.ai showed that it fetches this repository despite its long history.
- **A script instead of a program.** Claude Code starts a hook through Git Bash or, without it, PowerShell, and no one command line works in both. Many people with this equalizer have no Git Bash. PowerShell alone takes longer to start than the whole check.
- **The checker itself in the plug-in** would check with another engine than the one that plays.

## Consequences

- One built program is committed, against the rule for build output. `Build-PluginLauncher.ps1` builds it, `ConfigCheck/PluginLauncher/built-from.txt` records the hash of its sources, and a Pester test fails when they differ.
- The plug-in follows the account to every computer, so its hook has to succeed silently where the equalizer is missing. `programs/eqapo-xt` without an extension is a shell script that does so on other systems.
- `Bump-Version.ps1` writes the release version into the manifest, because a plug-in is fetched again only when its version changed. A change to the plug-in reaches people with the next release.
- The fixed parts of the skill describe `main`. Someone with an older version may read of a command it lacks; the reference of the installed version and the check correct that.
