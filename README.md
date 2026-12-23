# LuaCOM

This repository is a **consolidated fork** of the original [davidm/luacom](https://github.com/davidm/luacom). It merges the most critical advancements, bug fixes, and modernizations from across the entire GitHub fork ecosystem into a single, definitive codebase compatible with modern Lua environments.

Beyond consolidation, the **Extended Lua API** has been reactivated by carefully porting the original codebase in `src/library/luacom5.lua` to the modern **Lua 5.5** standard. To ensure reliability, the internal test bench (`src/test/luacom_tests5.lua`) has been slightly modernized and restored to a passing state, although some tests remain inactive or not implemented. Additionally, the (legacy) **HTML Help interface** has been re-enabled for better documentation integration on Windows, and a standardized version string has been introduced via `luacom._VERSION` for easier version tracking.

## Consolidation Overview

This version was built by systematically analyzing the fork tree and merging the most active and advanced branches. The goal was to unify fragmented improvements that existed in isolation for years.

### Integrated Forks & Contributions
The following "ahead" branches have been merged into this master:

*   **[Eunsolfs/luacom53](https://github.com/Eunsolfs/luacom53) (+67 commits):** Major Lua 5.3/5.4 support, 64-bit integer handling, and modern type conversion.
*   **[fiendish/luacom](https://github.com/fiendish/luacom) (+42 commits):** Critical stability patches, memory leak fixes (especially in SAFEARRAY handling), and refactoring using smart pointers.
*   **[moteus/luacom](https://github.com/moteus/luacom) (+35 commits):** The modern architectural foundation for Lua 5.2/5.3 compatibility and Appveyor CI integration.
*   **[udbg/luacom](https://github.com/udbg/luacom) (+1 commit):** Added modern **xmake** build system support.
*   **[shere-avintec/luacom](https://github.com/shere-avintec/luacom) (+1 commit):** CI/CD environment optimizations.
*   **[JoshuaTiffany/luacom](https://github.com/JoshuaTiffany/luacom) (+1 commit):** Metadata and build-info updates.
*   **[Cr4xy/luacom](https://github.com/Cr4xy/luacom):** Added date rounding, COM ownership fixes, record conversion, thread-local code pages, and 64-bit variant handling.
*   **[OneLuaPro/luacom](https://github.com/OneLuaPro/luacom):** Added the CMake build environment in `build`.

## Key Features & Improvements

-   **Broad Compatibility:** Support for Lua 5.1, 5.2, 5.3, 5.4 and 5.5.
-   **64-Bit Support:** Proper handling of 64-bit integers and modern Windows architectures.
-   **Memory Safety:** Fixed several severe memory leaks in SAFEARRAY decoding and Connection Points.
-   **Smart Pointers:** Internal refactoring to use `tCOMPtr` (Smart Pointers) for more robust COM reference counting.
-   **Modern Build Systems:**
    -   **xmake:** Native support via `xmake.lua`.
    -   **CMake/LuaRocks:** Slightly updated `CMakeLists.txt` for modern deployment.
    -   **CMake/OneLuaPro:** Separate build environment in `build`
-   **New Methods:** Added `luacom.ReleaseComObject(obj)` for manual reference control when dealing with non-standard COM servers.
-   **Unicode/Codepage:** Improved UTF-8 and ANSI codepage handling.

## COM lifetime and conversion behavior

LuaCOM keeps COM objects alive during callbacks, tracks event subscriptions, checks metadata, and releases partial conversion results on failure. It also preserves exact 64-bit integer values and routes `RoundTrip` conversion errors through `luacom.config.abort_on_API_error` and `luacom.config.last_error`.

LuaCOM passes English (United States) as the language of each call, so `Range.Formula` in Excel takes English formulas on every computer. Older versions passed the language of Windows. `luacom.config.locale = "system"` brings that back, see the manual.

The standalone DLL retains its Lua helpers, in-process server registration, and message loop. `releaseConnection(obj)` releases only the last connection made. Repeated calls do not release older connections. `ReleaseComObject` and garbage collection attempt to release all tracked subscriptions.

A compiler with C++11 support is required. The NMake build uses the MSVC C++14 mode. The CMake, NMake, and xmake builds embed Lua source so the helper code uses the same Lua runtime as the DLL.

## Fork Lineage
As identified by an automated fork-tree analysis, the fragmented state of the project prior to consolidation is illustrated below. Many isolated improvements, which had never been combined, were found to be contained within these forks.
```txt
davidm/luacom
|-- JoshuaTiffany/luacom (+1)
|-- udbg/luacom (+1)
|__ moteus/luacom (+35)
    |-- cybercode3/luacom (+35)
    |-- littleboss01/luacom (+35)
    |-- fiendish/luacom (+42)
    |-- chenlia2013/luacom (+30)
    |-- Eunsolfs/luacom53 (+67)
    |-- Socol111/luacom (+30)
    |__ shere-avintec/luacom (+31)
```

Through the systematic resolution of conflicts and the merging of these branches, this unified 'Super-Fork' was created. The consolidated logic employed to build this definitive repository is represented in the graph below:

``` txt
davidm/luacom (Original)
|-- JoshuaTiffany/luacom (+1)   [MERGED]
|-- udbg/luacom (+1)            [MERGED]
|__ moteus/luacom (+35)         [MERGED]
    |-- fiendish/luacom (+42)   [MERGED]
    |-- Eunsolfs/luacom53 (+67) [MERGED]
    |-- shere-avintec (+31)     [MERGED]
    |-- (others: cybercode3, littleboss01, Socol111, chenlia2013) [UP-TO-DATE]
```

## License
This project follows the original LuaCOM license (MIT/X11). See the [COPYRIGHT](COPYRIGHT) file for details.
