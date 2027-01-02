# Configurations are checked by the engine's own load

An AI that writes a configuration cannot hear the result, and the engine passes over most mistakes without a message (issue #642). We check the text with a *check load*: `EngineSetup::check` makes `FilterEngine` read the configuration with its own command readers, report every line, and stop before anything runs. `ConfigCheck.exe` adds the rules on top. The knowledge of the syntax stays in the command parsers.

## Considered options

- **A separate grammar**, in Go, in a language server or as a data file. Around thirty commands are parsed by C++ code that is forgiving in its own way for each of them. A second description would have to follow every change to it, and it would be wrong exactly where the check is needed.
- **An ordinary load with a trace**, as the benchmark does. It loads plug-ins and impulse responses, which takes seconds and runs foreign code on text a model has just written. It also skips every line below a `Device:` or `If:` that does not apply here.
- **Stricter parsers.** Exports from other programs and old configurations rely on what the parsers forgive.
- **A language server.** Claude Code picks one by file extension, and configurations are plain `.txt`, so it would claim every text file.
- **An MCP server.** A tool runs when the model decides to call it, and a model that does not know its line is wrong has no reason to.

## Consequences

- A filter whose `initialize()` returns other channel names than it was given has to override `IFilter::resultingChannels`. The check load uses that in place of initializing it.
- Every new command needs an entry in `readBackCoverage` (`ConfigCheck/ReadBack.cpp`) and a section in `ConfigCheck/claude-plugin/skills/config/reference.md`. The test suite fails without them.
- What only shows during initialization is not found: a plug-in that will not load, or an impulse response in an unknown format.
