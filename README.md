
```hexl
// `..`は無制限に式を代入できる型
// これが戻り値の場合、スコープをつけることができる。
scope:<T>type {..}


// if:"pub" ..契約情報
// jmp::endはjmp型の型
// jmpは一つのスコープ内のみで有効
cond:<T>struct<scope<T>> {
    if"pub": Self(expr: expr) {
        jmp::is_true(expr)
    }
    
    elif"pub":Self(self: Self, expr:expr) {
        jmp::is_true(expr)
    }
    else"pub": scope<T>(self: Self)
    // jmp先
    end:jmp::end
}
```