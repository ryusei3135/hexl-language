
<p align="center">
  <img src="icon.svg" width="128" />
</p>


```hexl
// `..`は無制限に式を代入できる型
// これが戻り値の場合、スコープをつけることができる。
scope:<T>type {..}


// if: ..契約情報
// jmp::endはjmp型の型
// jmpは一つのスコープ内のみで有効
cond:<T>struct<scope<T>> {
    if: Self(expr: expr) {
        jmp::is_true(expr)
    }
    
    elif:Self(self: Self, expr:expr) {
        jmp::is_true(expr)
    }
    else: scope<T>(self: Self)
    // jmp先
    end:jmp::end
}
```

ブロック修飾に名前を付けると、その名前の`()`位置に呼び出し側のスコープをinline展開できます。

```hexl
run:(): block {(expr:expr)*} {
    before: int 1
    block()
    after: int 2
}

run() {
    supplied: int 3
}
```