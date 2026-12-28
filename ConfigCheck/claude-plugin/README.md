# Equalizer APO XT for Claude

This plugin helps Claude write configurations for [Equalizer APO XT](https://github.com/115dkk/EqualizerAPO-XT), the system-wide equalizer for Windows.

- A skill teaches Claude the configuration syntax.
- In Claude Code on the computer that has the equalizer, a hook checks a configuration with the engine of the installed equalizer before Claude's file tools save it. When the equalizer is using the file and would not follow a line, the file stays as it was and Claude gets the reason. Files that a shell command changed are checked right after the command.

The check needs Equalizer APO XT 2.119 or newer. `programs/eqapo-xt.exe` only finds the installation and starts its `ConfigCheck.exe`, so the check is always the one of the version that plays. It runs on that computer, makes no connection, and changes no configuration. On a computer without the equalizer the hook does nothing.

On claude.ai, add the marketplace `115dkk/EqualizerAPO-XT` and turn the plugin on. Claude Code signed in to the same account loads it too. In a terminal:

```
claude plugin marketplace add 115dkk/EqualizerAPO-XT --sparse .claude-plugin ConfigCheck/claude-plugin
claude plugin install eqapo-xt@equalizer-apo-xt
```

[How to use it](https://github.com/115dkk/EqualizerAPO-XT/wiki/AI-assistants)
