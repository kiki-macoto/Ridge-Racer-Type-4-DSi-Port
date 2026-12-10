# -R4- Ridge Racer Type 4 DSi Port

PlayStation 版『R4 -RIDGE RACER TYPE 4-』（日本版）を、ニンテンドー DSi（DSi モード）で動かすための
非公式の**静的リコンパイル**プロジェクトです。ゲームの MIPS コードを C に変換し、PS1 のハードウェア
（GPU・GTE・SPU・CD・MDEC など）の代わりをする小さなランタイムと一緒に、BlocksDS で ARM のコードにビルドします。

> **このリポジトリにはゲームのデータもコードも含まれていません。また、これは極めて実験的なビルドですので、導入は自己責任でお願いします。**
> 実行ファイル・テクスチャ・音声・ムービー、それらを変換したもの（`ds/source/gen/`、`ds/nitrofs/`、
> ROM）は、**自分で所有するディスク**から各自の手元で作ります。生成物を配布しないでください。
> 本プロジェクトはバンダイナムコエンターテインメントとは関係ありません。
> コード内の英語注釈、および一部関数にAIを使用しています。

## 必要なもの

- 自分で持っている『R4』日本版ディスクのイメージ（`.cue` + `.bin`）
- Windows + PowerShell 7
- Docker Desktop（ビルドに BlocksDS のイメージ `skylyrac/blocksds:slim-v1.24.0` を使います）
- 実機の DSi / 3DS（DSi モード、TWiLight Menu++ など）、または DSi モードの melonDS
  - melonDS の DSi モードには、自分の本体から吸い出した BIOS / NAND が必要です（同梱していません）。

## 作り方（詳しいやり方はほぼRE4DSと同じです。）

```powershell
# 1. ディスクからファイルを取り出す → disc/
./tools/extract_disc.ps1 -Image "D:\path\to\R4.cue"

# 2. MIPS コードを C に変換し、EXE を NitroFS に置く → ds/source/gen/, ds/nitrofs/
./tools/recompile.ps1

# 3. XA 音楽とムービーを DS 向けに変換 → ds/nitrofs/
./tools/xa_extract.ps1
./tools/movie_extract.ps1

# 4. ビルド（Docker を起動しておく） → ds/rr4ds_dsi.nds
./build.ps1 -DSi
```

できた `ds/rr4ds_dsi.nds` を SD カードにコピーして、DSi モードで起動します。

## 操作

| DS | PS1 |
|----|-----|
| 十字キー | 方向キー |
| A / B / X / Y | ○ / × / △ / □ |
| L / R | L1 / R1 |
| START / SELECT | START / SELECT |

下画面は使用しません。（今後のアップデートで改善予定）

## 状態

- タイトル、グランプリ、タイムアタック、メモリーカード（SD へのセーブ）、XA 音楽、効果音、
  ムービーが動きます。（GPはmelonDSで遊ぶことをお勧めします。）
- 速度を稼ぐため、コースのテクスチャは縮小しています。
- 既知の問題
  - スタート時の信号（ランプと表示板のカウント）が変化しません。
  - 夕方のコースで、道路に黒いノイズが出ることがあります。
  - 特にGPモード×3人称（音あり）の実機でのFPSが安定しません。（20FPS程度）
  - アトラクトモードの車の描画に不具合があります。

## フォルダ構成

| パス | 内容 |
|------|------|
| `tools/` | ディスクの展開、解析、リコンパイラ（`Recomp.cs`）、変換スクリプト |
| `tools/hooks.txt`, `patches.txt` | リコンパイル時に差し替える関数やパッチの一覧 |
| `ds/source/rt/` | PS1 ハードウェアの代わりをするランタイム（GPU → DS 3D、GTE、SPU、CD、MDEC など） |
| `ds/arm7/` | ARM7 側（描画リストの処理、サウンド） |
| `docs/NOTES.md` | 開発メモ（英語、調査と判断の記録） |

## デバッグ用ビルド

`make DSI=1 "DEFINES=-DPANEL_ON=1"` でビルドすると、下画面をタップしてデバッグ表示と設定パネルを
開けるようになります。通常のビルドでは開けません。

## ライセンス

ゲーム本体（プログラム・グラフィック・音声・ムービーなど）は対象外で、その権利は各権利者に帰属します。
このリポジトリにゲームのデータは含まれていません。
