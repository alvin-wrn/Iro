# Publishing

Add-ons live in this repository, under `plugins/`, and are published by GitHub Actions when they get to `main`. To publish yours, open a pull request with its folder. To update it, raise its `version`.

## What happens then

1. [`plugins.yml`](../.github/workflows/plugins.yml) builds every extension from its source. No DLL is accepted in the repository.
2. The DLLs go to the release named `plugins`, as `<id>-<version>.dll`. One that is already there is never replaced: a change without a new version stops the publishing.
3. `tools/mkindex.c` checks every manifest and writes `plugins/index.json`, with the address, the size and the SHA-256 of every file.

Iro reads that catalog, downloads the files of what the user asks for, and installs them only if all of them have the size and the SHA-256 of the catalog.

## The program

A tag `v1.2.3` equal to `IRO_VERSION` in `src/app/version.h` builds, tests and publishes that version.
