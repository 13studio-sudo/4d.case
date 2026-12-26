# shared_ui: the interface code of the four apps

- `C4dUi`: theme, SETTINGS window, ribbon, keyboard. `C4dZip`: the preset zip.
- `C4dSuite`: the start choice (manual, Claude, open source model), SETTINGS > Control and the ABOUT window.
- `C4dFolder`: the work folder. With MCP an app writes only in there. Every place that writes asks `mayWrite`; `target` checks a path of a request; `place` gives the default folder.
- `python/open_model_chat.py`: a chat in the console that gives an open source model the MCP tools of an app. Standard library only.
  It talks to any server with an OpenAI-style `/v1/chat/completions` address, such as Ollama.

Change it here, then run `python tools/build/sync_shared.py`. Needs Dear ImGui 1.92 or newer (docking) and nlohmann json.
