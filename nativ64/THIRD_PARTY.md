# Third-party material

## AMD addrlib (MIT)

The former texture tiler used tables generated from AMD addrlib. The tables and generator
are in commit `dd4436c`. Its license follows for reference.

```
Copyright (C) 2007-2026 Advanced Micro Devices, Inc. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of this
software and associated documentation files (the "Software"), to deal in the Software
without restriction, including without limitation the rights to use, copy, modify, merge,
publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons
to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
DEALINGS IN THE SOFTWARE.
```

## Weather fixes and weather picker (GPL-3.0-or-later)

The weather fixes in `crates/nativ64-title/src/hooks/titlefixes.rs` (the clear, the time
offset stubs and the scaled blend) and the weather picker in
`crates/nativ64-title/src/hle/cheats/script/weather.rs` follow PengVIn's
`crates/pengvin-loader/src/weather.rs` and its mod menu (commit 4789c53). PengVIn credits the
leads, the functions' addresses and most globals to sov87/larp-weather-fix
(`rust/weather.rs`, commit 4a675df). Both are GPL-3.0-or-later. Every address, byte and
argument was read again in the 1.0.2.1 executable before use.
