# Perfect Pivot

Offline Spanish <-> English chat translation for Melee Unlocked.

Other players' Spanish or English chat lines show in the language you pick (Settings > Chat > Translate chat).
Everything runs on your PC with Mozilla's [Bergamot](https://github.com/browsermt/bergamot-translator) engine,
the engine Firefox translates pages with, and Firefox's tiny Spanish/English models (about 17 MB each).
Nothing is sent anywhere. A line takes well under 100 ms.

## Install

Melee Unlocked launcher > Mods > Perfect Pivot > Get. Or unzip `PerfectPivot.zip` from the releases into the game folder
(it holds `Mods/Plugins/PerfectPivot/`).

## Build (Windows, Visual Studio 2022)

```
git clone --recurse-submodules https://github.com/Hero88go/perfect-pivot
set CMAKE_POLICY_VERSION_MINIMUM=3.5
cmake -S perfect-pivot -B build -G "Visual Studio 17 2022" -A x64
copy build\lib\pcre2-8-static.lib build\lib\pcre2-8.lib   (after the first build of pcre2)
cmake --build build --config Release --target perfect_pivot pp_check
```

`pp_check <folder>` loads the DLL from a folder with `models/esen` and `models/enes` and translates test lines both ways.
Models: Firefox Translations (Remote Settings, `translations-models`, version 1.0 tiny), MPL-2.0.

License: MPL-2.0.
