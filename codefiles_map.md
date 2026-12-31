## Codebase size
Total files processed: 96
Lines of code by extension:
  .py: 15771 lines (96 files)
  .yaml: 0 lines (0 files)
Total lines of code: 15771
Total tokens: 137975
Markdown files (not in LOC): 13
Markdown lines (not in LOC): 1458
## End Codebase size

---

### FILE_MAP Tree
├── wasm/
│   ├── ohl_api.c
│   └── ohl_api.h
├── logic/
│   ├── flipflop.c
│   ├── gates.c
│   ├── alu.h
│   ├── alu.c
│   ├── gates.h
│   ├── compound_logic.h
│   ├── reg16.c
│   ├── reg16.h
│   ├── flipflop.h
│   └── compound.c
├── virtual_silicon/ [18905 LOC, 137340 tokens]
│   ├── tests/ [4103 LOC, 23228 tokens]
│   │   ├── regression/ [52 LOC, 582 tokens]
│   │   │   └── [] test_golden_numbers.py [52 LOC, 582 tokens]
│   │   ├── [] test_core.py [36 LOC, 144 tokens]
│   │   ├── [] test_memory_hierarchy.py [422 LOC, 2299 tokens]
│   │   ├── [] test_transformer.py [166 LOC, 807 tokens]
│   │   ├── [] test_fpga.py [381 LOC, 2527 tokens]
│   │   ├── [] test_compiler.py [349 LOC, 2033 tokens]
│   │   ├── [] test_memory.py [83 LOC, 385 tokens]
│   │   ├── [] test_engine.py [252 LOC, 1200 tokens]
│   │   ├── [] test_benchmark.py [151 LOC, 777 tokens]
│   │   ├── [] test_scheduler.py [235 LOC, 1058 tokens]
│   │   ├── [] test_workload.py [134 LOC, 657 tokens]
│   │   ├── [] test_cli.py [143 LOC, 582 tokens]
│   │   ├── [] test_power_area.py [216 LOC, 1592 tokens]
│   │   ├── [] test_noc.py [319 LOC, 1872 tokens]
│   │   ├── [] test_moe.py [147 LOC, 739 tokens]
│   │   ├── [] test_compute.py [95 LOC, 485 tokens]
│   │   ├── [] test_rtl.py [147 LOC, 933 tokens]
│   │   ├── [] test_search.py [369 LOC, 2247 tokens]
│   │   ├── [] test_asic.py [262 LOC, 1533 tokens]
│   │   └── [] test_ops.py [144 LOC, 776 tokens]
│   ├── vse/ [14693 LOC, 113422 tokens]
│   │   ├── search/ [1476 LOC, 11658 tokens]
│   │   │   ├── [] co_search.py [398 LOC, 3221 tokens]
│   │   │   ├── [] search.py [439 LOC, 3223 tokens]
│   │   │   ├── [] architecture.py [348 LOC, 2655 tokens]
│   │   │   └── [] model_space.py [291 LOC, 2559 tokens]
│   │   ├── physics/ [458 LOC, 5429 tokens]
│   │   │   └── [] gate.py [458 LOC, 5429 tokens]
│   │   ├── cli_cmds/ [1306 LOC, 7482 tokens]
│   │   │   ├── [] codesign.py [108 LOC, 1225 tokens]
│   │   │   ├── [] args.py [358 LOC, 2096 tokens]
│   │   │   ├── [] asic.py [240 LOC, 1220 tokens]
│   │   │   ├── [] search.py [432 LOC, 2128 tokens]
│   │   │   └── [] fpga.py [168 LOC, 813 tokens]
│   │   ├── benchmark/ [217 LOC, 3117 tokens]
│   │   │   ├── [] target.py [71 LOC, 1208 tokens]
│   │   │   ├── [] roofline.py [140 LOC, 1810 tokens]
│   │   │   └── [] benchmark.py [6 LOC, 99 tokens]
│   │   ├── distill/ [370 LOC, 3182 tokens]
│   │   │   └── [] engine.py [370 LOC, 3182 tokens]
│   │   ├── graphs/ [432 LOC, 4026 tokens]
│   │   │   ├── [] graph.py [257 LOC, 1503 tokens]
│   │   │   └── [] graph_moe.py [175 LOC, 2523 tokens]
│   │   ├── fpga/ [1137 LOC, 8336 tokens]
│   │   │   ├── [] spec.py [225 LOC, 1602 tokens]
│   │   │   ├── [] rtl.py [305 LOC, 2799 tokens]
│   │   │   ├── [] validate.py [303 LOC, 2055 tokens]
│   │   │   └── [] sim.py [304 LOC, 1880 tokens]
│   │   ├── silicon/ [1169 LOC, 9601 tokens]
│   │   │   ├── sram/ [425 LOC, 3859 tokens]
│   │   │   │   └── [] sram_array.py [425 LOC, 3859 tokens]
│   │   │   ├── [] process.py [143 LOC, 973 tokens]
│   │   │   ├── [] power.py [362 LOC, 2845 tokens]
│   │   │   └── [] area.py [239 LOC, 1924 tokens]
│   │   ├── core/ [3759 LOC, 23002 tokens]
│   │   │   ├── [] compute.py [193 LOC, 2009 tokens]
│   │   │   ├── [] types.py [345 LOC, 1548 tokens]
│   │   │   ├── [] tile.py [383 LOC, 3419 tokens]
│   │   │   ├── [] pe_families.py [149 LOC, 1251 tokens]
│   │   │   ├── [] core.py [441 LOC, 2003 tokens]
│   │   │   ├── [] noc.py [211 LOC, 2298 tokens]
│   │   │   ├── [] memory.py [540 LOC, 2636 tokens]
│   │   │   ├── [] builders.py [537 LOC, 2404 tokens]
│   │   │   ├── [] memory_hierarchy.py [453 LOC, 3070 tokens]
│   │   │   └── [] engine.py [507 LOC, 2364 tokens]
│   │   ├── report/ [625 LOC, 4420 tokens]
│   │   │   ├── [] formatting.py [455 LOC, 3456 tokens]
│   │   │   └── [] result.py [170 LOC, 964 tokens]
│   │   ├── asic/ [791 LOC, 5363 tokens]
│   │   │   ├── [] loop.py [389 LOC, 2641 tokens]
│   │   │   └── [] physical.py [402 LOC, 2722 tokens]
│   │   ├── models/ [1048 LOC, 12176 tokens]
│   │   │   ├── vse_s1/ [256 LOC, 2998 tokens]
│   │   │   │   ├── [] spec.py [179 LOC, 2099 tokens]
│   │   │   │   └── [] costs.py [77 LOC, 899 tokens]
│   │   │   ├── [] moe_config.py [53 LOC, 376 tokens]
│   │   │   ├── [] moe.py [137 LOC, 1797 tokens]
│   │   │   ├── [] ops_matmul.py [37 LOC, 763 tokens]
│   │   │   ├── [] layer.py [139 LOC, 2030 tokens]
│   │   │   ├── [] accuracy.py [140 LOC, 1117 tokens]
│   │   │   ├── [] transformer.py [74 LOC, 717 tokens]
│   │   │   ├── [] routing.py [34 LOC, 239 tokens]
│   │   │   ├── [] config.py [39 LOC, 328 tokens]
│   │   │   ├── [] ops.py [7 LOC, 109 tokens]
│   │   │   ├── [] ops_attention.py [51 LOC, 949 tokens]
│   │   │   └── [] ops_base.py [81 LOC, 753 tokens]
│   │   ├── compiler/ [451 LOC, 4529 tokens]
│   │   │   ├── [] precision.py [152 LOC, 1155 tokens]
│   │   │   └── [] compiler.py [299 LOC, 3374 tokens]
│   │   ├── [] rtl.py [467 LOC, 4365 tokens]
│   │   ├── [] cli.py [434 LOC, 2554 tokens]
│   │   ├── [] workload.py [495 LOC, 3923 tokens]
│   │   └── [] scheduler.py [58 LOC, 259 tokens]
│   ├── [] module.json [34 LOC, 228 tokens]
│   ├── [] compute_example.py [32 LOC, 120 tokens]
│   └── [] conftest.py [43 LOC, 342 tokens]
├── tests/ [140 LOC, 1189 tokens]
│   ├── golden/ [140 LOC, 1189 tokens]
│   │   ├── [] stage1_demo.txt [6 LOC, 118 tokens]
│   │   ├── [] disk_words.txt [57 LOC, 434 tokens]
│   │   ├── [] m1_demo.txt [15 LOC, 155 tokens]
│   │   ├── [] stage2_demo.txt [9 LOC, 178 tokens]
│   │   ├── [] stage3_demo.txt [27 LOC, 158 tokens]
│   │   └── [] os_session.txt [26 LOC, 146 tokens]
│   ├── test_gates.c
│   ├── test_stage1.c
│   ├── test_flipflop.c
│   ├── test_stage2.c
│   ├── test_api.c
│   ├── test.h
│   ├── test_stage3.c
│   ├── test_scheduler.c
│   ├── os_golden.sh
│   ├── main.c
│   └── test_alu.c
├── documentation/ [1890 LOC, 22986 tokens]
│   ├── [] roadmap.md [133 LOC, 2393 tokens]
│   ├── [] Hardware_lab.md [1059 LOC, 10855 tokens]
│   ├── [] tutorials.md [32 LOC, 531 tokens]
│   ├── [] README.md [177 LOC, 2780 tokens]
│   ├── [] usage.md [302 LOC, 3622 tokens]
│   ├── [] architecture.md [70 LOC, 862 tokens]
│   └── [] isa.md [117 LOC, 1943 tokens]
├── demos/
│   ├── demos.c
│   └── demos.h
├── web/ [2473 LOC, 53060 tokens]
│   ├── [] ohl.js [19 LOC, 22702 tokens]
│   ├── [] terminal.js [287 LOC, 3330 tokens]
│   ├── [] dashboard.js [215 LOC, 2340 tokens]
│   ├── [] style.css [100 LOC, 2378 tokens]
│   ├── [] api.js [256 LOC, 3428 tokens]
│   ├── [] main.js [481 LOC, 4991 tokens]
│   ├── [] model.js [214 LOC, 2805 tokens]
│   ├── [] README.md [73 LOC, 1119 tokens]
│   ├── [] editor.js [725 LOC, 8824 tokens]
│   ├── [] index.html [103 LOC, 1143 tokens]
│   └── ohl.wasm
├── basics-OS/
│   ├── shell/
│   │   ├── shell.o
│   │   ├── shell.c
│   │   └── shell.h
│   ├── filesystem/
│   │   ├── filesystem.o
│   │   ├── filesystem.h
│   │   └── filesystem.c
│   ├── traps/
│   │   ├── traps.o
│   │   ├── traps.h
│   │   └── traps.c
│   ├── assembler/
│   │   └── assembler.c
│   ├── memory/
│   │   ├── memory.o
│   │   ├── memory.h
│   │   └── memory.c
│   ├── cpu/
│   │   ├── cpu.c
│   │   ├── cpu.o
│   │   └── cpu.h
│   ├── build/
│   │   └── assembler
│   ├── vm.o
│   ├── program.asm
│   ├── Makefile
│   ├── guest_os.asm
│   ├── kernel.asm
│   ├── vm
│   ├── vm.c
│   ├── program.bin
│   ├── hello_file.asm
│   ├── stack.c
│   ├── disk.img
│   ├── shell.asm
│   ├── os_strings.h
│   └── countdown.asm
├── memory/
│   ├── memory.h
│   ├── memory.c
│   ├── screen.h
│   └── screen.c
├── core/
│   ├── compound.h
│   ├── scheduler.h
│   ├── component.c
│   ├── debugger.h
│   ├── component.h
│   ├── circuit.c
│   ├── clock.h
│   ├── signal.c
│   ├── scheduler.c
│   ├── clock.c
│   ├── debugger.c
│   ├── circuit.h
│   ├── compound.c
│   └── signal.h
├── experiments/
│   ├── stage2_alu_demo.c
│   ├── stage1_disk_demo.c
│   ├── stage3_cpu_demo.c
│   ├── m1_demo.c
│   └── screen_demo.c
├── interconnect/
│   ├── bus.c
│   └── bus.h
├── cpu/
│   ├── cpu16.c
│   ├── os_disk_bytes.h
│   └── cpu16.h
├── build/
│   ├── wasm/
│   │   └── ohl_api.o
│   ├── logic/
│   │   ├── alu.o
│   │   ├── reg16.o
│   │   ├── flipflop.o
│   │   ├── gates.o
│   │   └── compound.o
│   ├── demos/
│   │   └── demos.o
│   ├── memory/
│   │   ├── memory.o
│   │   └── screen.o
│   ├── core/
│   │   ├── debugger.o
│   │   ├── scheduler.o
│   │   ├── signal.o
│   │   ├── circuit.o
│   │   ├── component.o
│   │   ├── clock.o
│   │   └── compound.o
│   ├── interconnect/
│   │   └── bus.o
│   ├── cpu/
│   │   └── cpu16.o
│   ├── screen_demo
│   ├── m1_demo
│   ├── stage3_cpu_demo
│   ├── stage1_disk_demo
│   ├── stage2_alu_demo
│   └── ohl_tests
├── Makefile
├── .gitignore
├── [] codefiles_map.md [18 LOC, 93 tokens]
└── [] project_tools.md [18 LOC, 645 tokens]
### End Tree