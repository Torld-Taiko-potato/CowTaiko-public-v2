# CowTaiko（牛太鼓）

CowTaiko（公式略称：牛太鼓）は、[YataiDON](https://github.com/Yonokid/YataiDON)をベースにした太鼓シミュレータです。C++と[raylib](https://www.raylib.com/)で書かれています。

> **注意:** 現在は開発中のプロジェクトです。仕様やデータ形式は予告なく変わることがあります。
> このリポジトリは公開用ソースです。ストーリーモードのデータ・画像・曲・解禁条件は含まれず、代わりに最小構成のサンプルデータ（`cowtaiko/story.json`、`cowtaiko/unlock.json`、`Songs/Sample/`）が入っています。

## 特徴

- TJA形式の譜面を演奏できる太鼓シミュレータ
- ストーリーモード（演奏バトルで進むモード）
  - 難易度はイージー／ノーマル／ハード／？？？
  - レベル・Cowコイン・店・称号などの育成要素
- モード切替（選曲画面でF6）
- 解禁システム（曲・称号）、Cowコイン（選曲画面でF7購入）
- 段位道場（TaikoNauts形式の`dan.json`を直接読み込み）
- `.cowpack`形式の暗号化パック（AES-256-CBC＋HMAC、復号はメモリ上のみ）
  - ※難読化レベルの仕組みであり、DRMではありません
- Discord Rich Presence対応（配布版のみ。公開ソースでは application_id 未設定のため無効）
- 選曲コレクション（難易度から選ぶ／曲名で探す／おすすめの曲）
- スキンシステム（スキン本体はこのリポジトリに含まれません。配布版ではインストーラーが配置します。ソースからビルドする場合は `Skins/PyTaikoGreen/` を別途用意してください。自動ダウンロードはしません）
- 譜面分岐（普通／玄人／達人）対応

## 動作環境

- Windows 10以降
- メモリ: 実測で最大約1.4GB使用。RAM 8GBあれば快適、4GBはギリギリです

その他のプラットフォーム（Linux／macOS／Android／iOS等）はベースのYataiDON由来のコードを含みますが、CowTaikoとしての動作確認は限定的です。

## 操作方法

既定キーは次郎式です。

| 操作 | キー |
|---|---|
| 左カッ | D |
| 左ドン | F |
| 右ドン | J |
| 右カッ | K |
| 決定 | ドン |
| 左右移動 | カッ |
| 戻る | Escape |
| モード切替（選曲画面） | F6 |
| 解禁購入（選曲画面） | F7 |
| ストーリー難易度変更（マップ） | F9 |
| ストーリーセーブ消去（マップ） | Delete |

## ビルド

Windows（MSYS2/MinGW64）＋CMake＋Ninjaでのビルドを想定しています。

ベースのYataiDONのビルド手順は上流のWikiを参照してください。

- [Windows (MSYS2/MinGW64)](https://github.com/Yonokid/YataiDON/wiki/Building-Windows-MSYS2)
- [Linux](https://github.com/Yonokid/YataiDON/wiki/Building-Linux)
- [macOS](https://github.com/Yonokid/YataiDON/wiki/Building-macOS)
- [Android](https://github.com/Yonokid/YataiDON/wiki/Building-Android)
- [iOS](platform/ios/README.md)

ネットワーク機能は、`.env`に`NETWORK_URL`と`NETWORK_AUTH_KEY`を設定した場合のみ有効になります（`.env`はコミットしないでください）。

## ライセンスと帰属

- 本体はYataiDON（GPL-3.0）ベースです。改変して配布する場合は、GPL-3.0に従ってソースコードの公開が必要です。友達へ渡すだけでも配布に当たります。
- ライセンスの詳細は`LICENSE`ファイルを参照してください。
- ストーリーデータ・画像・曲・解禁条件・スキンはこのリポジトリに含まれません。

### ベースプロジェクト

- [YataiDON](https://github.com/Yonokid/YataiDON) by Yonokid

### 使用ライブラリ

- [raylib](https://www.raylib.com/) - A simple and easy-to-use library to enjoy videogames programming.
- [SDL3](https://github.com/libsdl-org/SDL) - Cross-platform development library for audio, input, and graphics.
- [SQLite](https://www.sqlite.org/) - Self-contained, serverless SQL database engine.
- [RapidJSON](https://github.com/Tencent/rapidjson) - Fast JSON parser/generator for C++.
- [toml++](https://github.com/marzer/tomlplusplus) - TOML config file parser and writer for C++.
- [spdlog](https://github.com/gabime/spdlog) - Fast C++ logging library.
- [Lua](https://github.com/marovira/lua) - Lightweight, embeddable scripting language.
- [sol2](https://github.com/ThePhD/sol2) - C++ binding library for Lua.
- [cpptrace](https://github.com/jeremy-rifkin/cpptrace) - Stacktrace library for C++.
- [libsndfile](https://github.com/libsndfile/libsndfile) - Library for reading and writing audio files.
- [libsamplerate](https://github.com/libsndfile/libsamplerate) - Sample rate converter for audio.
- [FFmpeg](https://ffmpeg.org/) - Complete, cross-platform multimedia framework.
- [PortAudio](http://www.portaudio.com/) - Cross-platform audio I/O library.
- [miniz](https://github.com/richgel999/miniz) - Single-file ZIP/DEFLATE library.
