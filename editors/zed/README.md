# Bento for Zed

Open a `.bento` file for syntax highlighting, bracket matching, indentation and a declaration outline that lists named fields under their structs. These work without a language server. For live diagnostics, hover and same-file go-to-definition, install `bto-lsp` separately; the extension does not download it.

## Install from source

1. Build Shokado with `make` and install Rust with `rustup` if needed. Zed builds the Rust extension and Tree-sitter parser; you don't need the Tree-sitter CLI to install it.
2. In Zed's command palette, run **zed: install dev extension** and select **`editors/zed`**, not the repository root or the grammar directory.
3. Put `bto-lsp` on your `PATH`, or set its absolute path in Zed settings. For a debug build of this repository, set the following in the project's `.zed/settings.json`, replacing `/path/to/shokado` with the actual checkout path:

   ```json
   {
     "lsp": {
       "bto-lsp": {
         "binary": {
           "path": "/path/to/shokado/.build/debug/bin/bto-lsp",
           "arguments": ["-i", "/path/to/shokado/.build/debug"]
         }
       }
     }
   }
   ```

Each `-i` adds a directory containing compiled `.sbc` modules. For `import std`, point it at the directory containing `std.sbc`, not the `std/` source directory. Open a trusted project in Zed to allow its language server to start. Use **editor: restart language server** after changing the command; use **zed: open log** if startup fails.

To use the server's outline instead (for example, to include enum members), set `languages.Bento.document_symbols` to `"on"` in your project or user settings. Leave it unset or `"off"` for the default Tree-sitter outline.

## Working on the grammar

The grammar describes declarations and balanced groups for editing, not compiler validation. Edit `tree-sitter-bento/grammar.js` and its corpus tests. Inside that directory, run `tree-sitter generate --abi 14` with Tree-sitter CLI 0.25.10, then `tree-sitter test`. Leave generated files out of the PR.

The `Zed grammar` workflow runs the same checks on grammar PRs. On a push to `main` that changes the grammar or workflow, it also publishes the tested `parser.c` and `tree_sitter/parser.h` to `zed-grammar`, creating the branch on its first run. The publish job needs permission to push to that branch. Zed fetches this generated branch, so a fresh install requires the first publish to have succeeded. Installing the extension does not run the generator.
