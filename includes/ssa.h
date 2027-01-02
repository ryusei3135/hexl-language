#pragma once

#include "common.h"


enum InstructionKind {
    IRK_Add,
    IRK_Sub,
    IRK_Mul,
    IRK_Div,
    IRK_Mov,
    IRK_Ret,

    IRK_Label,
    IRK_Mem,
    // valにidx
    IRK_ConstNum,
    IRK_END_FUNC,
    // 以下のbaseはスタック上のオブジェクトの位置(IR_INDIRECTならそこに置いたポインタの先)
    // val=読んだ値, left=base, right=オフセット
    IRK_Load,
    // val=base, left=オフセット, right=書く値
    IRK_Store,
    // left=引数を保存する場所, right=何番目の引数か
    IRK_Param,
    // left=渡す値
    IRK_Arg,
    // left=アドレスを渡すオブジェクトのbase
    IRK_ArgAddr,
    // val=戻り値(なければUINT32_MAX), left=関数名, right=直前に並ぶ引数の数
    IRK_Call,
    IRK_Jmp, 
    IRK_JmpIf,
    // val=アドレス, left=スタック上のオブジェクトのbase
    IRK_Addr,
    // val=読んだ値, left=ポインタの値
    IRK_LoadPtr,
    // val=ポインタの値, right=書く値
    IRK_StorePtr,
    // val=結果, left=ずらす値, right=ずらすビット数
    // `idiv`の余り
    IRK_Mod,
    IRK_Shl,
    // 符号を保つ右シフト
    IRK_Shr,
    // val=結果(0か1), left, right=比べる値。typeは結果の型で、比べる幅は値の型で決まる
    IRK_Eq,
    IRK_Lt,
    IRK_Gt,
    IRK_Le,
    IRK_Ge,
    IRK_Ne,
    // インラインアセンブラの1行 left=行の文字列 (str_table)
    IRK_Asm,
    // フラグを立てる。直後に`IRK_Jcc`を置く。val=計算に使う作業用の値, left, right
    IRK_CmpFlags,
    IRK_AddFlags,
    IRK_MulFlags,
    // val=`enum JmpCc`, left=ラベルのid, right=スコープ
    IRK_Jcc,
    // `asm {}`の始まりと終わり。レジスタの退避と、オペランドの書き戻し
    IRK_AsmBegin,
    IRK_AsmEnd,
    // left=値を置いたスタックのbase, right=オペランド名 (str_table), type=値の型
    // valが`ASM_IMM`なら即値で、leftは数値の文字列 (str_table)
    IRK_AsmOperand
};

enum InstructionType {
    IRT_I64,
    IRT_I32,
    IRT_U64,
    IRT_U32,
    IRT_I8,
    IRT_I16,
    IRT_U16,
    IRT_STACK,
    IRT_STATIC,
    IRT_FUNC,
};


#define IR_INDIRECT 0x80000000u
#define ASM_IMM 0u

struct Instructions {
    enum InstructionKind* kinds;
    enum InstructionType* types;
    // 公開する定義のリストstr_tableのidx
    uint32_t* global_def_list;
    // stackの変数はここを参照する
    // 詳細は、src/compiler/ir/mem_store/README.md
    enum OpSize** stack_frame;
    // スコープ内でのidx まだなにもない場合は`-1`
    int stack_frame_idx;
    // サイズにかかわらず、pushした数をカウント
    int alloc_counter;
    // バイトサイズ
    uint32_t alloc_len;
    // stack_frame自体の長さ
    uint32_t stack_frame_cap;
    uint32_t stack_frame_len;
    // global_def_listの情報
    uint32_t global_list_cap;
    uint32_t global_list_len;

    NodeIdx* val_idx;
    NodeIdx* left_idx;
    NodeIdx* right_idx;
    // 命令を作った文や式の位置
    struct Span* spans;

    uint32_t ir_len;
    uint32_t ir_cap;
};


int push_ssa_ir(
    struct Instructions* ssa,
    enum InstructionKind k,
    enum InstructionType t,
    const NodeIdx val,
    const NodeIdx l,
    const NodeIdx r
);