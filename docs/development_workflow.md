# Development Workflow

This document describes how changes are made, reviewed, and released in this repository.

## Branches and Pull Requests

`main` always contains working code: changes are not pushed to it directly, but merged through pull requests, after the CI workflow passes on them.

1. Create a branch from an up-to-date `main`, with a short descriptive name (e.g., `feature/deferred-shading`, `fix/mesh-buffers`, `docs/v0.9.0-status`):

   ```powershell
   git switch main
   git pull
   git switch -c feature/deferred-shading
   ```

2. Commit the changes on the branch (one or more commits, following the commit message conventions below), and push it:

   ```powershell
   git push -u origin feature/deferred-shading
   ```

3. Open a pull request on GitHub (the push output prints the link). The CI workflow runs on it; if it fails, push the fixes to the same branch.
4. Once the CI passes, merge the pull request with **Rebase and merge**, which replays its commits on top of `main` (keeping a linear history and the original commit messages, although the commits get new hashes), and delete the branch.
5. Update the local copy: `git switch main`, `git pull`, and `git branch -d <branch>`.

## Commit Messages

- The subject is a short imperative sentence in Title Case (e.g., `Cull the Nodes Outside the Camera's View Frustum`).
- The body starts with an introductory paragraph, followed by the `Summary:`, `Changes:` (grouped by area), `Notes:` (optional), `Validation:`, and `Conclusion:` sections.
- Each commit is a self-contained change that builds and passes the tests.

## Changelog

Every pull request with a notable change adds a line to the `[Unreleased]` section of the [Changelog](../CHANGELOG.md), under `Added`, `Changed`, `Deprecated`, `Removed`, `Fixed`, or `Security`.

## Diagrams

The diagrams are in `docs/diagrams/<subfolder>/`: each one is a Mermaid source (`<name>.mmd`) and its rendered image (`<name>.png`) side by side. The [diagrams guide](diagrams/README.md) has the index, the pinned command that renders them, and the steps to add one. `python docs/diagrams/diagrams.py check` (it needs only Python, and Git to look for ignored files) verifies that every image has its source and the reverse, and that no ignore rule of Git would leave a new one out of a commit (only a run where the diagram was made can see that); the Diagrams workflow runs it on every pull request. A new render of a diagram is committed only if it is more accurate or clearer than the image it replaces, together with its source, and diagrams go in `docs/` commits (a set of related diagrams with the documentation that shows them).

## Continuous Integration

Three workflows run on GitHub (`.github/workflows/`). **CI** runs on every pull request and every push to `main`: the formatting and the tags of the console messages, the Linux builds with GCC (Debug) and Clang (Release) with the unit and smoke tests on a virtual display, a build with the oldest CMake that the project accepts (3.26.4) with the unit tests, the consumer test (a project that adds the engine with `add_subdirectory()`), and the Windows builds with MSVC (Debug) and MinGW (Release) with the unit tests and the consumer build, which restore and save a binary cache of the vcpkg packages. **Diagrams** checks, on the same events, that every image of `docs/diagrams/` has its source. **Release** builds the Windows package when a release is published and attaches it to the release. The diagram below shows them.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/ci/ci_and_release.png" alt="ci_and_release" title="CI and Release Workflows" style="height:800px; width:auto;" />
</div>
<p><i>CI and release workflows</i></p>

## Versions

The project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html): before v1.0.0, minor versions (`0.x.0`) add features and may include breaking changes, and patch versions (`0.x.y`) only include fixes. Versions before v1.0.0 are published as pre-releases.

## Releases

1. Before opening the release pull request, update the diagrams and charts that the release makes obsolete (the chronograms always: they show the merged work), in `docs/` commits; then regenerate the diagrams with `python docs/diagrams/diagrams.py render`, look at each image against the code, and commit the images of the diagrams that changed (see the [diagrams guide](diagrams/README.md)).
2. In a release pull request (e.g., `release/v0.9.0`):
   - Rename the `[Unreleased]` section of the changelog to the version and date (e.g., `## [0.9.0] - 2026-10-08`), add a new empty `[Unreleased]` section above it, and update the comparison links at the end of the file.
   - Make sure that the `project()` version in the top-level `CMakeLists.txt` matches the new version.
   - Update the status of the README and the [Limitations](limitations.md) and [Future Work](future_work.md) documents if needed.
3. Merge the pull request once the CI passes.
4. On GitHub, draft a new release: create the tag (`v0.9.0`) on `main` when publishing, use the title `Release v0.9.0 - <Highlights>`, write the release notes (Overview, sections per area, Upgrade Notes when needed, Summary, and the full changelog link), and mark it as a pre-release before v1.0.0.
5. Publishing the release starts the Release workflow, which attaches the Windows package (`opengl-graphics-engine-<tag>-windows-x64.zip`) to it a few minutes later. Before the release, the package can be checked by starting the workflow manually (**Actions** > **Release** > **Run workflow**), which uploads it as an artifact of the run.
