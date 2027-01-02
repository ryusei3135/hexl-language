# hexas: GAS(AT&T記法, x86-64)アセンブラ

`.s` を ELF64 のリロケータブルオブジェクト(`.o`)にする。

```sh
make INCLUDE=<tkn.h などがある場所>
./hexas -o out.o input.s
gcc out.o -o prog
```

## compiler と共有しているもの
| 共有元 | 使い方 |
|---|---|
| `compiler/lex/lex.c` | 字句解析。`%` `$` `@` `#` `;` と改行は `scan.c` で先に処理する(lexer は変更なし) |
| `compiler/codegen/x64/encode.c` | 命令のエンコード(`and or xor test not neg mul div jcc` を追加) |
| `compiler/codegen/x64/x64.h` | レジスタ表とニーモニック表 |
| `ssa.h` の `InstructionKind` `InstructionType` | ニーモニック表の添字と、接尾辞のサイズ |
| `AsmGen` `Fixup` | 機械語の出力先と、飛び先の解決 |
| `objfmt/elf` | ELF の構造体とヘッダ |

SSA の `struct Instructions` は使っていない。仮想の値を扱う表現で、
`push` や実レジスタの指定を表せないため。

## 対応している範囲
- 命令: `mov movabsq movsbq movslq lea push pop add sub imul idiv mul div neg not and or xor cmp test`
  `jmp jcc call ret leave syscall cqo cdq sal shl shr sar setcc movzbl`
- サイズ: `b l q`
- オペランド: レジスタ、即値、`disp(%base)`、`sym+disp(%rip)`、ジャンプ先のラベル
- ディレクティブ: `.text .globl .type .comm .p2align .align .balign .section`(`.text` と `.note.GNU-stack` のみ)。
  `.size .file .ident` は無視する

## 未対応
- `.data` などのデータセクション、`.byte` `.quad` `.string`
- `(%rax,%rbx,4)`、間接ジャンプ
- 16bit、`movzbl`以外の`movz*`、`cmov`
- 式、文字定数、数字ラベル(`1:` / `1f`)

## GNU as との違い
`jmp` と `jcc` は常に rel32(as は近い飛び先なら短い形式を選ぶ)。
`.p2align` の詰め物は1バイトの `nop` の繰り返し。
