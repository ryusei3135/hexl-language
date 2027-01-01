# 概要
このフォルダは、メモリに値を置くIRのノードの生成と処理を
する関数群

## 仕組み (stack)
型と,typesの間に、`IRT_STACK`を挟む
rightは`Instruction`の`stack_frame`で参照する
一番上から前回と同じなら同じidx, もし前回より今回の方がおおきいなら、そのidx
の型のサイズを大きくし、そのidxを参照するもし、前回より今回の方が小さいなら、
新しくidxを作成しそこを参照する。

## 仕組み (static)
静的領域に置く値には`IRT_STATIC`を使う。IRのleftに静的領域内のバイトオフセット、
rightに保存する値のidxを記録する。領域は`IR.static_sizes`で管理する。
