# CowTaiko 暗号化パック .cowpack

公式譜面を「読み込んだ譜面をそのままダウンロード／コピーできない」形で
配るための暗号化パック。実装は `src/libs/cowpack.h/.cpp`。
旧TJAP3版の形式v1を踏襲した。

## 形式 v1

```
magic "COWP0001" (8) | salt (16) | iv (16) | HMAC-SHA256 (32) | AES-256-CBC暗号文
```

- 中身は譜面フォルダ（tja＋音源等）を丸ごと入れたZIP。
  ZIP内には `cowpack-manifest.json`
  （`{version, createdUtc, songs:[{id, tja}]}`、idは譜面フォルダ名）が入る。
- 鍵はパスフレーズ（下記「鍵管理」参照）＋パック毎の salt から
  PBKDF2-HMAC-SHA256（100,000回）で64バイト導出し、
  前半32バイトをAES-256鍵、後半32バイトをHMAC鍵に使う。
- HMACは encrypt-then-MAC で、magic|salt|iv|暗号文 全体にかかる。
  改ざん・破損したパックはHMAC不一致で弾かれ、曲として列挙されない。
- 旧TJAP3版との差分: 旧版のパスフレーズ・PBKDF2回数などの詳細は
  引き継ぎ資料に残っておらず、旧版で作ったパックも配布されていないため、
  レイアウト（magic／salt／iv／HMAC／AES-256-CBC／ZIP／manifest）は
  そのままに、パスフレーズと導出パラメータはこの実装で新たに定めた。
  旧TJAP3版のパックとは互換性が無い。

## 鍵管理の注意（重要）

**本物のパスフレーズは公開ソースには入っていない。** ゲームは次の順で
パスフレーズを探す（`src/libs/cowpack.cpp` の `passphrase()`）。

1. 環境変数 `COWTAIKO_COWPACK_PASSPHRASE`
2. キーファイル `cowtaiko/cowpack.key`（無ければ `cowpack.key`）。
   Windows版はインストーラー（CowTaikoSetup.exe）が、配布ビルド時に
   埋め込んだパスフレーズからこのファイルを書く。形式は
   `COWKEY1\n` ＋ XOR難読化したパスフレーズバイト列。
3. ビルド時注入: gitignore済みの `.env` に `COWPACK_PASSPHRASE=...` を
   書くか、`-DCOWPACK_PASSPHRASE=...` で configure すると exe に埋まる
   （APK/IPA/手動zip配布用）。
4. どれも無ければ公開プレースホルダ
   `cowtaiko-dev-placeholder-passphrase` を使う。公開ビルドで作った
   パックはこれで開くが、公式／ストーリーパックは開かない。

**これはDRMではない。** 配布exeやインストーラーを解析すれば
パスフレーズを取り出して全パックを復号できる。あくまで「フォルダを
そのままコピーされる／譜面ファイルが丸見えになる」ことを防ぐ
難読化レベルの対策。本気で守る必要が出たら、サーバーから
ユーザー毎の鍵と解禁状態を配る形にする必要がある。

パスフレーズを変えると、既存パック（公式／ストーリー）は開かなくなる。
変える場合は全パックを作り直すこと。

## 作成ツール

ゲームを起動せずにコマンドラインで作る（exeは CowTaiko.exe）:

```
CowTaiko.exe --cowpack-create <譜面フォルダ|zip> <出力.cowpack>
CowTaiko.exe --cowpack-list <pack.cowpack>
```

- フォルダは再帰的に丸ごと入る。zip入力も可（中身を詰め直す）。
- `.cowpack` 自身、`player-data.json`、既存の `cowpack-manifest.json` は
  入れない（manifestは生成し直す）。
- `.tja` が1つも無い入力はエラーになる。
- 作った `.cowpack` は公式フォルダ（config.toml の `official_path`）配下に
  置く。ジャンルフォルダの中でも、公式フォルダ直下でもよい。
  `unlock.json` は今まで通り公式フォルダ直下に平文で置く（パック内には
  入れない想定。入れても読まれない）。

## 読み込み

- 選曲画面は `.cowpack` を見つけると中の `.tja` を曲として列挙する
  （公式モード想定だが、置いたフォルダのモードでそのまま出る）。
  検索・ライブラリ索引にも入る。
- 曲は仮想パス `<packのパス>|<パック内エントリ>` で扱う
  （例: `CowTaikoOfficial/official.cowpack|曲名/曲名.tja`）。
- 復号は**メモリ上のみ**。平文の tja・音源をディスクに書くことはない。
  譜面はメモリ上のテキストからパースし、音源（WAVE）は復号したバイト列を
  libsndfile の仮想I/O／FFmpeg のメモリ入力でデコードする。
  選曲プレビューも同じ経路。ラウドネス測定はパック曲では行わず、
  フォールバックのゲインを使う。
- 復号済みパックは最大4個までメモリにキャッシュする
  （列挙・プレビュー・演奏で使い回すため）。
- 解禁条件（unlock.json）とは競合しない。パック内の曲は次のキーでも
  マッチする: パック内エントリパス（`曲名/曲名.tja`）、そのフォルダ名、
  パックのファイル名／拡張子なし名。従来通り tjaファイル名・曲名でも可。
  公式クリア時のCowコイン付与も通常通り。

## 未対応範囲

- パック内の BGIMAGE / BGMOVIE / PREIMAGE は読み込まない
  （BGMOVIE/PREIMAGE指定は無視され、ログに1行出る）。
- パック内の `dan.json` は読まない。段位道場は従来通り
  平文フォルダ（dan_path）で配る。
- パック内の `box.def` / `unlock.json` は読まない。
  ジャンル表示はパックを置いたフォルダ側の box.def に従う。
- 音源のループイントロ（`<音源名>_start.<ext>`）はパック内でも有効。

## 検証

- `tools/cowpack_test.cpp`: 作成（フォルダ／zip）→列挙→復号→
  改ざん検知（salt／暗号文を1バイト反転してHMACで弾く）まで単体確認。
  ビルド方法はファイル冒頭のコメント参照。

## 公式譜面パック（追加DL）

- 公式譜面は `official.cowpack`（暗号化済み）として配る。
- 公式モードでパックが無いとき、ゲームがバックグラウンドで
  `cowtaiko/official-pack.json` の `url` からDLし、HMAC検証を
  通ったものだけを公式フォルダへ置く。
- 公開ソースツリーでは `url` は空で、自動DLは無効。配布ビルド／
  インストーラーが実URL入りの `official-pack.json` を配置する。
- 復号はDL後・演奏時にメモリ上のみ。平文の譜面・音源はディスクに書かない。
- パック作成: `CowTaiko.exe --cowpack-create <公式譜面フォルダ> official.cowpack`
  を実行し、生成物を配布先へ置く。
