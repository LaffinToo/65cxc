# Host Tools Streaming Compilers (`tools/cxc.cxc` & `tools/cxc-c.cxc`)

`tools/cxc.cxc` and `tools/cxc-c.cxc` are host-side streaming compilers built to run with `cxcmachine.cxc` and `cxcrom.cxc`. The main change from the `apps/` version is that `tools/` streams input and output instead of working purely with in-memory buffers.

## How to Use
* Run `tools/cxc.cxc` or `tools/cxc-c.cxc` as a streaming pipeline (`< input` and `| disa.cxc` / `> output.bin`) with `cxcmachine.cxc` and `cxcrom.cxc` providing the machine/ROM side[cite: 1, 2, 3, 4].

## Host (`tools/`) vs. In-Memory (`apps/`)
* `tools/cxc.cxc` (`Host_CxC`) and `tools/cxc-c.cxc` (`Host_CxC_C`) stream source in (`$4000..$9000`) and stream compiled bytes out (`$0800`) via `run`, grouping state into `packet CompilerState`[cite: 1, 2].
* The `apps/` version (`CxC_Self`) used loose state globals and direct in-memory staging helpers (`set_source`, `set_target`, `stage_src`, `compile_cxc`, `main`) rather than streaming[cite: 1].