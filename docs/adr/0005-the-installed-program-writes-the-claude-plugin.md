# The installed program writes the Claude Code plug-in

Superseded by [ADR 0006](0006-the-claude-plugin-is-a-folder-of-the-repository.md): claude.ai refuses an entry with a `command` source.

The plug-in teaches an AI the configuration syntax and starts the checker, so both have to match the engine that is installed. The marketplace entry in `.claude-plugin/marketplace.json` therefore holds no plug-in files. It has a `command` source that finds the installation in the registry and runs `ConfigCheck.exe claude-plugin`, which writes the plug-in folder from the files installed beside it and prints its path. Claude Code repeats this in the background once per session, so an update of the equalizer brings its plug-in along within a session or two. The checker itself is new at once, because the hook starts the installed program.

## Considered options

- **Plug-in files in the repository** would describe the commands of `main` to someone who has an older version installed. The hook would also have to search for the program through a shell at every call, because the installation folder is named after the SIMD variant.
- **The program inside the plug-in**, as a release archive, would check with another version than the one that plays, and would make users download an unsigned program a second time.

## Consequences

- The plug-in needs Equalizer APO XT on the computer. Without it the installation of the plug-in fails and leaves nothing behind.
- Claude Code asks the user to accept the command. It does so in a terminal and not for a session that installs plug-ins by itself.
- An organization can turn `command` sources off. `claude --plugin-dir "%LOCALAPPDATA%\EqualizerAPO\claude-plugin"` still works after `ConfigCheck.exe claude-plugin` has run once.
- Names that begin with a point do not survive the artifact upload, so the template keeps `plugin.json` at its top and the program puts it into `.claude-plugin`.
