# Equalizer APO XT for Claude Code

This plugin helps Claude write configurations for [Equalizer APO XT](https://github.com/115dkk/EqualizerAPO-XT), the system-wide equalizer for Windows.

- A skill teaches Claude the configuration syntax.
- A hook checks a configuration with the engine of the installed equalizer before Claude's file tools save it. When the equalizer is using the file and would not follow a line, the file stays as it was and Claude gets the reason. Files that a shell command changed are checked right after the command.

The installed program writes this folder, so the syntax and the check come from the version that is installed. The check runs on this computer, makes no connection, and changes no configuration.

It is installed from the marketplace of the project, on a computer that has the equalizer:

```
claude plugin marketplace add https://raw.githubusercontent.com/115dkk/EqualizerAPO-XT/main/.claude-plugin/marketplace.json
claude plugin install eqapo-xt@equalizer-apo-xt
```

To check a file yourself, run `"@CONFIG_CHECK@" check <file>`.
