# My Sunbird plugins

## Add to Sunbird
Settings → Sunbird → add a repository and paste:

    TapochekQwq/sunbird-plugins

| Plugin | What it does |
|---|---|
| camera-mirror | Mirrors your own camera preview (only you see it). Windows x64 |

Updates are installed when Discord starts, if auto-update is enabled in Sunbird.

## Adding a plugin
Create a folder `plugins/<name>/` (name: letters, digits, `-`, `_`):

- `plugin.json`: `description`, plus `platform` and `permissions` if needed;
- `index.js`: the plugin code without the `// @` header;
- `native.c`: only if a DLL is needed; use `__DLL_URL__` and `__DLL_SHA256__` in `index.js`.

Push to `main` and GitHub Actions does the rest: builds, bumps the version and publishes a release.
Then add a row to the table above.
