# Equalizer APO XT for Claude Code

This plugin helps Claude write configurations for [Equalizer APO XT](https://github.com/115dkk/EqualizerAPO-XT), the system-wide equalizer for Windows.

- A skill teaches Claude the configuration syntax.
- A hook checks the text with the engine of the installed equalizer before Claude saves it. A line the engine would not follow is sent back to Claude with the reason, and the file in the configuration folder stays as it was.

The installed program writes this folder, so the syntax, the check and the engine always belong to the same version. Nothing is sent anywhere: the check runs on this computer and only reads files.

It is installed from the marketplace of the project, on a computer that has the equalizer:

```
claude plugin marketplace add https://raw.githubusercontent.com/115dkk/EqualizerAPO-XT/main/.claude-plugin/marketplace.json
claude plugin install eqapo-xt@equalizer-apo-xt
```

To check a file yourself, run `"@CONFIG_CHECK@" check <file>`.
