# Third-party code

These libraries are vendored (copied in unmodified) so the project builds
offline with no package manager beyond the system libraries.

| Library | Version | License | Source |
|---|---|---|---|
| Dear ImGui | 1.93.0 | MIT (`imgui/LICENSE.txt`) | https://github.com/ocornut/imgui |
| ImPlot | 1.1 | MIT (`implot/LICENSE`) | https://github.com/epezent/implot |
| nlohmann/json | 3.12.0 | MIT (`nlohmann/LICENSE.MIT`) | https://github.com/nlohmann/json |

Only the files the app needs are included (core sources plus the SDL3 and
OpenGL3 backends for ImGui).
