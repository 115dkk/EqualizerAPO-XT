# AI assistants

An AI that writes an Equalizer APO configuration usually gets some of it wrong. The syntax is not like that of other equalizers, and the equalizer passes over most mistakes without a message: the line is there, and nothing happens. EqualizerAPO-XT comes with a checker that says which lines will not do what they say, and with a plugin for [Claude Code](https://code.claude.com/docs) that runs it on everything Claude writes.

## Claude Code

You need EqualizerAPO-XT 2.119 or newer on the computer and Claude Code 2.1.229 or newer. In a terminal, run:

```
claude plugin marketplace add https://raw.githubusercontent.com/115dkk/EqualizerAPO-XT/main/.claude-plugin/marketplace.json
claude plugin install eqapo-xt@equalizer-apo-xt
```

The second command shows a command line and asks whether it may run. It looks up the installation folder in the registry and starts the installed `ConfigCheck.exe`, which writes the plugin. After an update of the equalizer, the plugin follows by itself within a session or two.

Then ask Claude for what you want, for example "put a correction for my headphones into Equalizer APO, only for the USB headset".

* **Claude knows the syntax of your version.** The plugin brings a reference of every command.
* **A mistake does not reach your ears.** The equalizer applies `config.txt` and the files it includes as soon as they are saved. When Claude is about to save one of them with a line the equalizer would not follow, the file is not saved, and Claude gets the reason and corrects it.
* **Your own lines stay out of it.** Only problems that Claude's change adds are reported.
* **Files that are not in use** are saved, and Claude is told what is wrong with them. That covers a new file in the configuration folder until `config.txt` includes it, and drafts anywhere else.
* **Shell commands** are checked after they ran, when they name a text file or the configuration folder. What they wrote is already playing by then.

The check runs on your computer. It does not change your configuration, it does not load your plug-ins, and it makes no connection. What it finds goes to Claude, with the lines concerned.

Without the marketplace, run `ConfigCheck.exe claude-plugin` in the installation folder. It prints the folder it wrote; start Claude Code with `claude --plugin-dir <folder>`.

## Other assistants, and checking by hand

`ConfigCheck.exe` is in the installation folder, next to `Editor.exe`. Any assistant that can run a program can use it, and so can you:

```
ConfigCheck check                 check config.txt and everything it includes
ConfigCheck check "my eq.txt"     check one file and what it includes
ConfigCheck info                  print the configuration file and the device names for Device: lines
```

`check` ends with exit code 0 when there are no errors and 1 when there are. It prints one entry for each finding:

```
config.txt:3: error: Only part of this line is read: the engine takes it as "Copy: L=0.5*L". ...
    Copy: L=0.5*L + 0.5*R
```

An *error* is a line the equalizer will not do as written. A *warning* is a line that works but probably not as meant, or that depends on something the check cannot see.

For an assistant in a chat window, paste the [configuration reference](Configuration-reference) into the conversation, or give it `claude-plugin\skills\config\reference.md` from the installation folder, which says the same in fewer words.

## What the check does not know

* Whether it sounds good. It only knows whether the equalizer does what the line says.
* Whether a VST plug-in loads or an impulse response has a format the equalizer can read. It looks whether the file is there. The Editor shows the rest on the line itself.
* Whether the output gets too loud. The [benchmark](Benchmark) measures that.
