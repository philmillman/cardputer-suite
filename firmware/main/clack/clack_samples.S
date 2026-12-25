// Puts the built-in sounds in the program, 4-byte aligned, as clack::SampleBank reads them.
// CLACK_SAMPLES_FILE is the file's path, from the build. The simulator builds this too, on a
// Mac and for a browser, whose assemblers want their own words for the same thing.
#if defined(__APPLE__)
  .section __TEXT,__const
  .globl _clack_samples_start
  .globl _clack_samples_end
  .p2align 2
_clack_samples_start:
  .incbin CLACK_SAMPLES_FILE
_clack_samples_end:
  .byte 0
#else
#if defined(__wasm__)
  .section .rodata.clack_samples,"",@
#else
  .section .rodata.clack_samples,"a",@progbits
#endif
  .globl clack_samples_start
  .globl clack_samples_end
  .type clack_samples_start,@object
  .type clack_samples_end,@object
  .p2align 2
clack_samples_start:
  .incbin CLACK_SAMPLES_FILE
clack_samples_end:
  .byte 0
  .size clack_samples_start, clack_samples_end-clack_samples_start
  .size clack_samples_end, 1
#endif
