# AI Blueprint Assistant

**Describe a gameplay idea in plain English and get a real, compiled Unreal Engine 5 Blueprint: nodes created, pins wired, ready to open and edit.**

> Status: early prototype (v0.1). Developed and tested with Unreal Engine 5.9 on Windows, using a local Ollama model (`llama3.1`).

<!-- Replace with your own recording: a 15-20 second GIF of typing a request and the Blueprint appearing. -->
![Demo](docs/demo.gif)

## What it does

You type a request in an editor window:

> *Print "Hello" two seconds after the game starts*

The plugin asks a language model to describe the graph, then builds it directly in the editor:

- creates a new Blueprint asset (Actor, Pawn or Character parent),
- adds variables,
- places nodes (events, function calls, branches, loops, math...),
- connects them with exec and data pins,
- compiles the Blueprint and opens it.

The result is a normal Blueprint. Nothing is generated at runtime and the plugin is not needed in a packaged game.

## Why it works this way

The model never touches Unreal objects. It only returns a small JSON description of the graph, and a deterministic C++ builder turns that JSON into nodes:

```
 "Print Hello after 2 seconds"
            │
            ▼
   ┌─────────────────┐   OpenAI-compatible API
   │  LLM client     │ ─────────────────────────►  Ollama / LM Studio / cloud
   │  (async HTTP)   │ ◄─────────────────────────  JSON graph description
   └────────┬────────┘
            ▼
   ┌─────────────────┐
   │  Graph builder  │   UK2Node_* creation, pin lookup,
   │  (C++, editor)  │   schema-checked connections
   └────────┬────────┘
            ▼
     Compiled Blueprint asset
```

Keeping the model away from engine internals makes the output predictable: the model can only use a fixed vocabulary of nodes and pin names, and every mistake is reported in the log instead of crashing the editor.

## Features

- Editor window (Tools → AI BP: Open Assistant) with prompt box, status and a log of what was built
- Works with any **OpenAI-compatible endpoint**: Ollama and LM Studio (local, free, private) or a cloud API
- Asynchronous requests, the editor does not freeze while the model is thinking
- Automatic left-to-right node layout
- Automatic type conversion between pins (for example number to string)
- Clear error reporting: unknown functions, missing pins and refused connections are listed with the pins that were available
- API key is stored per user (not in the project config) or read from an environment variable

## Supported nodes

| Category | Nodes |
|---|---|
| Events | BeginPlay, Tick, ActorBeginOverlap, ActorEndOverlap, EndPlay, AnyDamage |
| Flow | Branch, Sequence, ForLoop, DoOnce, FlipFlop, Delay |
| Variables | Declare (bool, int, float, string, name, vector), Get, Set |
| Math | Add, Subtract, Multiply, Divide, comparisons, AND / OR / NOT, random range, MakeVector |
| Actor | Get/Set location, add world offset, add local rotation, hide, collision, destroy |
| Other | Print String, Get Player Pawn |

The list is intentionally small and easy to extend: each entry is a function name plus its pin names in the system prompt.

## Quick start

1. Copy the plugin folder into `YourProject/Plugins/` and build the project.
2. Install [Ollama](https://ollama.com) and run `ollama pull llama3.1`.
3. Open *Edit → Editor Preferences → Plugins → AI Blueprint Assistant* and set the Base URL (`http://127.0.0.1:11434`) and Model (`llama3.1`).
4. Open *Tools → AI BP: Open Assistant*, type a request and press **Generate Blueprint**.

For a cloud model, set the Base URL and Model of your provider and provide the key through the `AIBP_API_KEY` environment variable.

Tip: the first request to a local model can take a while because the model has to be loaded into memory. If requests time out, raise the HTTP timeouts in your project's `Config/DefaultEngine.ini`:

```ini
[HTTP]
HttpTimeout=300
HttpConnectionTimeout=60
HttpReceiveTimeout=300
HttpSendTimeout=300
HttpActivityTimeout=300
```

## Limitations

This is an early prototype, and it is better to say so up front:

- **Small graphs only.** Roughly up to 8-10 nodes. Larger requests become unreliable, especially with small local models.
- **Model quality matters a lot.** A small local model may ignore instructions or copy the examples from the prompt. A larger or cloud model is noticeably more accurate.
- **No components yet.** The generated Blueprint is empty apart from its graph, so events such as overlap need a collision component added by hand.
- **Creates new Blueprints only.** It does not edit existing ones.
- **Fixed node vocabulary.** The model can only use the nodes listed above.
- **Editor only.** Windows and Unreal Engine 5.9 are the only tested setup.
- Your request and the system prompt are sent to whichever endpoint you configure. Use a local model if that matters.

## Roadmap

- [ ] Add components (collision, mesh) to generated Blueprints
- [ ] "Fix it" loop: send builder errors back to the model and retry automatically
- [ ] More nodes: casts, arrays, ForEach, input events, timers
- [ ] Edit existing Blueprints
- [ ] Streaming responses and a cancel button
- [ ] Automated tests for the graph builder
- [ ] Other Unreal Engine versions

## Tech

C++ (editor module), Slate UI, Unreal Blueprint graph API (`UK2Node_*`, `UEdGraphSchema_K2`), asynchronous HTTP and JSON, prompt design for structured output.

## License

<!-- Choose one (MIT is a common choice for portfolio projects) and add a LICENSE file. -->

## Author

Built by **<YOUR NAME>**. Feedback and ideas are welcome, please open an issue.
