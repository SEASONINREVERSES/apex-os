# Apex OS Milestone 27 — Third-Party Utility Fixture

This Markdown document exercises **CommonMark 0.31.2** and *GitHub Flavored Markdown* (`--github`) parsing inside unmodified upstream **md4c v0.6.0** (`MD2HTML.EXE`) running in Ring 3 on Apex OS AMD64. Its length intentionally exceeds the `2,048`-byte kernel anonymous pipe ring buffer so `stdin` -> `stdout` streaming hits blocking pipe backpressure and dynamic `realloc()` buffer growth.

## 1. Inline Formatting, Entities & Links

- Named HTML entities (exercising `bsearch()` in `entity.c`): &copy; 2026 Apex OS &mdash; &euro;0 clean-room MIT, non-breaking&nbsp;space, comparisons `a` &lt; `b` &amp; `c` &gt; `d`, quotes &ldquo;exact&rdquo; &amp; &lsquo;oracle&rsquo;.
- Numeric and hexadecimal entities: &#65;&#80;&#69;&#88; &#x2605; &#x2192; &#x00E9;.
- Strikethrough & emphasis: ~~stale claim~~ replaced by ***verified byte-for-byte parity***.
- Autolink: https://github.com/SEASONINREVERSES/apex-os and [reference link][apex-repo].
- Percent-encoding test: [sample query](https://example.org/path%20one/test?a=1&b=2#sec-1).

[apex-repo]: https://github.com/SEASONINREVERSES/apex-os "Apex OS Repository"

## 2. GFM Comparison Table

| Utility | Upstream Release | License | Domain | Pipe Mode |
| :--- | :--- | :--- | :--- | :---: |
| `XXD.EXE` | `vim/vim` `v9.1.1616` | Vim | Hex dump & reverse | Yes |
| `MINIGZIP.EXE` | `madler/zlib` `v1.3.2` | Zlib | RFC 1952 gzip DEFLATE | Yes |
| `MD2HTML.EXE` | `mity/md4c` `v0.6.0` | MIT | CommonMark / GFM HTML | Yes |

## 3. Task Lists & Nested Blockquotes

- [x] Verify PE32+ IAT imports resolve cleanly (`KERNEL32.DLL` + `MSVCRT.DLL`)
- [x] Stream payload larger than `2,048` bytes across anonymous kernel pipes
- [x] Persist outputs to strict-8.3 FAT32 (`C:\M27\`) and survive cold reboot
- [ ] Advance to Milestone 28 desktop-launched external application workflow

> Outer quote explaining deterministic oracle checks:
>
> > Nested quote: every byte produced inside QEMU AMD64 Ring 3 is extracted via
> > `mcopy` after `fsck.fat 4.2` validation and hashed against native host `gcc`
> > binaries compiled from the exact same unmodified upstream tarballs.

## 4. Fenced Code Block

```c
#include <stdio.h>
int main(void) {
    const char *msg = "Apex OS AMD64 <Ring 3> & M27 \"parity\"";
    puts(msg);
    return 0;
}
```

## 5. Multi-Paragraph Backpressure Section

Paragraph Alpha: `0123456789abcdef` repeated to ensure multiple `512`-byte `MSVCRT.DLL` stdio disk buffers, multiple `2,048`-byte pipe transfers, and non-trivial `deflate` LZ77 back-references when chained into `MINIGZIP.EXE -c -6`.

Paragraph Beta: `0123456789abcdef` repeated with distinct headings, ordered lists, and code spans:

1. Read `M27DOC.MD` from `\APEX\M27DOC.MD`.
2. Render CommonMark + GFM HTML via `MD2HTML.EXE --github`.
3. Compress HTML stream via `MINIGZIP.EXE -c -6` into `C:\M27\PIPE.GZ`.
4. Decompress `C:\M27\PIPE.GZ` via `MINIGZIP.EXE -d -c` into `C:\M27\PIPE.OUT`.
5. Hex-dump first 48 bytes of `C:\M27\PIPE.GZ` via `XXD.EXE -l 48` into `C:\M27\GZHDR.HEX`.

Paragraph Gamma: Backslash escapes \*literal\* \[brackets\] \`ticks\` \\backslash\\ and hard line break:  
Final verified line &mdash; end of M27 Markdown fixture.
