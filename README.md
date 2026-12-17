# NamLooper

## AI Disclaimer

See [AI Usage Notice](AI_DISCLAIMER.md) for the role of AI and human oversight.

## Introduction

NamLooper is an experimental personal-use MIDI looping VST3 for REAPER, written in C++20 using JUCE. It offers 16 independent lanes, host-synchronized capture, selectable loop lengths, and configurable MIDI pad triggers. Version 0.1.0.

## Resources

- [Build, testing and REAPER usage](docs/USAGE.md)
- [HTML interface simulator](ui/index.html) (not the actual MIDI processing plugin)
- [JUCE](https://github.com/juce-framework/JUCE), pinned to 8.0.12 by the build configuration

Offline engine and host integration checks passed during development; live performance validation is pending.

## License

NamLooper's original source code and documentation are available under the [MIT License](LICENSE).

JUCE 8.0.12 is an external dependency and is not covered by NamLooper's MIT license. JUCE is dual-licensed under AGPL-3.0 and the [commercial JUCE 8 license](https://juce.com/legal/juce-8-licence/); see the [pinned JUCE license](https://github.com/juce-framework/JUCE/blob/8.0.12/LICENSE.md).

If you distribute a compiled plugin containing JUCE under its open-source terms, the combined work must comply with AGPLv3, including corresponding-source and notice requirements. A suitable commercial JUCE license may be required for distribution outside those terms. No compiled plugin binaries or vendored JUCE code are distributed by this repository.
