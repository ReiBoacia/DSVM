# Third-party notices

## SQLite 3.55.0

DSVM statically links the SQLite amalgamation. SQLite's authors dedicate the deliverable code to the public domain. The original headers are retained in the source snapshot. See [the authors' statement](https://sqlite.org/copyright.html) and [the distribution notice](third_party/sqlite/NOTICE.txt) for the source URL and archive digest.

## Windows and the compiler runtime

The x64 portable core uses the statically linked Release MSVC runtime. Microsoft retains its rights in the runtime. The [Microsoft distribution terms](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution) apply to redistribution. The package contains no separate SDK, debug runtime, redistributable installer, compiler, font or system DLL. Windows supplies Win32, DWM and the installed interface fonts and symbols at runtime. TDM-GCC is a separate compatibility build tool. The release binaries were built with MSVC.

## Project assets

DSVM includes its own icon artwork, interface translations and text rules. Third-party product names identify applications detected by the local rules. DSVM's Required Notice applies to the project's own work. It does not transfer ownership of third-party code or names.

## Offline semantic components

SO and DKB are independent DSVM project artefacts. The DKB stores original rules and public reference links. See packs/knowledge/catalog.json. This build contains none of the evaluation archives or raw private survey records.

The optional Deep CPU pack contains Qwen3-1.7B in Q4_K_M form from Unsloth and a separate DSVM fine-tuned adapter. See [the model](https://huggingface.co/Qwen/Qwen3-1.7B) and [the quantized distribution](https://huggingface.co/unsloth/Qwen3-1.7B-GGUF). See packs/lrm/NOTICE.txt and LICENSE-Qwen.txt for provenance, modifications and the Apache 2.0 terms. llama.cpp b13171 and the C headers use the MIT license. The linked OpenMP component is covered by its own LLVM terms. The pack includes LICENSE-llama.txt and LICENSE-LLVM-OpenMP. The helper requires the existing x64 Microsoft Visual C++ runtime. No remote inference service or developer environment is packaged.

## Offline metadata inherited from B.3

The version of the original SQLite rules stays in catalog.json. The separate R4 index and its digest are documented in packs/knowledge/public-catalog.json. No private device observations, application installers or web scripts are embedded. No training uses this index.

- [Wikidata contributors](https://www.wikidata.org/wiki/Wikidata:Licensing) provide structured statements, identifiers, labels and aliases under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/). The index is a selection and transformation. It does not contain Wikipedia page text, images or the Steam catalog.
- [Microsoft Windows Package Manager Community Repository](https://github.com/microsoft/winget-pkgs) metadata is used under MIT. Copyright (c) Microsoft Corporation. All rights reserved. See packs/knowledge/LICENSE-winget.txt. This covers the repository material only. No software listed there is redistributed.
- [GitHub Linguist](https://github.com/github-linguist/linguist) language and extension associations are used under MIT. Copyright (c) 2017 GitHub, Inc. See packs/knowledge/LICENSE-linguist.txt. The index does not include language grammars or sample repositories.
- Engine, runtime, container and packaging checks were authored for this project using public documentation. They include no game data or vendor executables. No Ludusavi, PCGamingWiki or Steam store database is included. Product names and marks belong to their respective owners.

## Windows directory patterns and data formats

The offline layout catalog is built from the project rule set and project-authored checks. Its local review covers 72 seed patterns and 93 additions. The project rights holder permits redistribution of the compiled rules and source records. The structural checks, user-interface text and examples are project work. Product names are used for identification.

See packs/knowledge/layout-sources.json for per-rule references, evidence limits, version scope, review records and additional implementation references. The fact digests identify project-authored records. The cited pages, upstream source text and third-party software are not bundled. The WinGet reference is subject to LICENSE-winget.txt. No model training or external lookups use these entries in this build.

## B.3 R5 evidence checks

The ledger includes 23 provider reviews, six of which revisit existing references. These checks draw on published Android SDK, Cargo, Gradle, Microsoft Windows, Teams, REDmod, Ren'Py and ComfyUI material. The local comparison used a limited set of ComfyUI public declarations at three revisions. Its LICENSE contains the GPL version 3 text. The catalog includes only references, file digests and independent descriptions of the checks. No comparison files, personal data or third-party project scripts are bundled with the layout pack. The pack revision and rule identifiers remain unchanged.

## GPU setup

The separate DSVM offline setup kit includes only the project script, hashes and instructions. It does not grant rights to, install drivers for or redistribute NVIDIA software. The user supplies their own authorized builds from [llama.cpp b13171](https://github.com/ggml-org/llama.cpp/releases/tag/b13171). The [NVIDIA terms and notices](https://docs.nvidia.com/cuda/eula/index.html) apply separately. Do not redistribute third-party libraries under the DSVM license.
