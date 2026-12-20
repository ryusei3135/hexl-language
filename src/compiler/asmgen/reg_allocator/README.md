# レジスタアロケータ

SSA値ごとに保存場所 (`VLK_Register` / `VLK_Stack`) と型を記録し、レジスタの所有者も管理します。利用中のレジスタが足りない場合は次の候補を退避対象として返すため、呼び出し側で値をスタックへ保存してから再利用します。

スタック上の実際のslot割り当てとSSA値との対応付けは、`mem_allocator/` が管理します。値の最後の使用後にslotを解放し、後続のspillで再利用します。

`convert_ssa_to_asmcode()` は関数ラベルごとにアロケータをリセットし、値の残り使用回数が0になった時点でレジスタを解放します。現在のx64バックエンドでは `r8` / `r9` を割り当て対象にしています。

主なAPI:

- `init_register_allocator()` / `del_register_allocator()` — 初期化と破棄
- `reset_register_allocator()` — 関数境界で状態をリセット
- `allocate_value_register()` — SSA値を割り当て、必要ならspill対象を返す
- `get_value_location()` — SSA値の現在の保存場所を取得
- `release_value()` — SSA値の保存場所を解放
- `reserv_reg()` / `free_reg()` — レジスタの予約と解放
