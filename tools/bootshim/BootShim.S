_Head:
  adr   x1, _Payload    /* Set _Entry address */
  b     _Start          /* Jump to the real code */

#ifndef TRAMP_BASE
#define TRAMP_BASE 0x10000000   /* 蹦床暂存址：256MB，远离加载/写区间 */
#endif

#if REQUIRES_KERNEL_HEADER == 1
_StackBase:
  .quad FD_BASE         /* Text Offset */

_StackSize:
  .quad FD_SIZE         /* Image Size */
  .quad 0               /* Flags */
  .quad 0               /* Reserved */
  .quad 0               /* Reserved */
  .quad 0               /* Reserved */
  .ascii "ARM\x64"      /* ARM64 Magic */
  .long 0               /* Reserved */
#endif

_Start:
  mov   x4, x1
  ldr   x5, =FD_BASE
  cmp   x4, x5
  beq   _Entry
  ldr   x6,  =FD_SIZE

  //
  // 蹦床（trampoline）：把「拷贝循环 + 跳转」先复制到 FD 尾部之外
  // （FD_BASE+FD_SIZE，独立于源/目标区间），再跳过去执行拷贝。
  // 修复：Android 启动流程会把 combo 重定位到任意地址（真机实测
  // 0x400000→0x480000），源区间与 FD_BASE 目标区重叠时，旧的单段
  // 正向拷贝会用 FV 数据覆盖 shim 自身代码 → Synchronous Abort。
  // 蹦床体只用寄存器（x4=src, x5=dst, x6=len 原样传入），无文字池，
  // 位置无关，复制到哪都能跑。
  //
  adr   x7, _CopyLoop
  mov   w0, #24            /* 6 words: ldp/stp/subs/b.ne + br x5 + pad */
  ldr   x8, =TRAMP_BASE    /* 固定远端暂存址：0x10000000（256MB，远离任何
                              加载地址与 0x400000 写区间——零重叠余量风险） */
_TrampCopy:
  ldr   w2, [x7], #4
  str   w2, [x8], #4
  subs  w0, w0, #4
  b.ne  _TrampCopy

  //
  // 残留擦除：[FD_BASE+FD_SIZE+24, src_end) —— 蹦床之后的旧 FD 尾复本。
  // 顺手清零防后续误读；护栏：仅 shim 位于擦除区下方（近加载）时执行，
  // 高加载（shim 落在擦除区间内）跳过防自擦。8B 对齐零写。
  //
  add   x9, x5, x6         /* 擦除起点 = dst_end + 蹦床 24B */
  add   x9, x9, #24
  add   x10, x4, x6       /* src_end */
  cmp   x4, x9
  b.hs  _SkipErase
_EraseLoop:
  cmp   x9, x10
  b.hs  _SkipErase
  str   xzr, [x9], #8
  b     _EraseLoop
_SkipErase:
  br    x8                 /* 进入蹦床 */

_CopyLoop:                 /* 蹦床体（在 FD 尾外执行） */
  ldp   x2, x3, [x4], #16
  stp   x2, x3, [x5], #16
  subs  x6, x6, #16
  b.ne  _CopyLoop
  br    x5                 /* x5 = FD_BASE → FV 入口 */

  .ltorg                /* 文字池必须落在 _Payload 之前（否则 FD 追加会覆盖池） */

_Entry:
  br    x5

_Dead:
  b     _Dead

.text
.align 4

_Payload:


