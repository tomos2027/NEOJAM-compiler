# 【IchigoJam/RP2040-Zero】7曲を選んで鳴らすPSG Music Box――3声MMLとANY KEY STOPの仕組み

**Qiitaタグ案：** `IchigoJam` `RP2040` `BASIC` `PSG` `電子工作`

## はじめに

Waveshare RP2040-Zero用のIchigoJam BASICで動作する **PSG Music Box** を紹介します。`VIDEO 9` のカラーメニューから数字の `1`～`7` を選ぶだけで、BGMや効果音を再生できます。

曲によって声数と再生後の動作が異なり、MARIO GROUNDとMARIO UNDERは3声の無限ループ、そのほかは2声または1声の短い楽曲・効果音です。再生中の `ANY KEY=STOP` は、プログラム終了ではなく「停止してメニューへ戻る」仕組みになっています。

本記事は、リビジョン `adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86` の `psg_music_box.bas` を基に、全ソースコードと曲構成を整理したものです。

## 特徴

- `VIDEO 9` を使う7項目のカラーメニュー
- 数字 `1`～`7` による曲・効果音の選択
- 最大3声の `PLAY` MML
- すべての曲データに `T150` を指定
- MARIO GROUNDとMARIO UNDERは任意キーで停止するまで無限ループ
- STAGE CLEARとGAME OVERは2声、DEATH・COIN・1UPは1声
- 再生中の任意キーで停止し、メニューへ復帰
- 短い曲・効果音は1回の再生後に自動でメニューへ復帰

## 必要なものと配線

### 必要なもの

| 品目 | 用途 |
|---|---|
| Waveshare RP2040-Zero | 本体 |
| IchigoJam-RP2040Zeroファームウェア | BASIC、VIDEO 9、PSG音声機能 |
| VIDEO 9の画面を表示できるディスプレイ | 曲選択メニューの表示 |
| USBキーボード | 数字キーによる選曲と停止操作 |
| 小型アンプ＋スピーカー | PSG音声の再生 |
| 配線材 | GP14とGNDの接続 |
| PC | ファームウェア書き込みやプログラム転送 |

### 音声の配線

リポジトリのPSG音声出力に沿って、GP14の信号をアンプへ入力し、スピーカーはアンプ側へ接続します。

```text
RP2040-Zero GP14 ── アンプ入力
RP2040-Zero GND  ── アンプGND
アンプ出力       ── スピーカー
```

`psg_music_box.bas` 自体には接続ピンのコメントがありません。GP14への接続は、リポジトリのPSG音声出力および本体マニュアル側の案内を参照してください。

GP14は3.3Vロジック出力です。スピーカーを直接駆動する構成ではないため、アンプまたは適切なドライバ回路を使います。アンプの音量は絞った状態から調整してください。

## ソースコード

以下が、対象リビジョンの `examples/psg_music_box.bas` 全コードです。

```basic
1 '*** PSG MUSIC BOX ***
2 VIDEO 9:CLS:COLOR 11
3 ?"* PSG MUSIC BOX *"
4 COLOR 15
5 ?"1:MARIO GROUND"
6 ?"2:MARIO UNDER"
7 ?"3:STAGE CLEAR"
8 ?"4:GAME OVER"
9 ?"5:DEATH"
10 ?"6:COIN"
11 ?"7:1UP"
12 COLOR 7:?"ANY KEY=STOP"
13 IF INKEY() GOTO 13
14 K=INKEY():IF !K GOTO 14
15 IF(K>48)*(K<56)GOTO(K-48)*100+200
16 GOTO13
90 PLAY
91 GOTO2
300 A="T150O5L8EEREREC4G4R4O4G4R4":B="T150O5L8CCRCRO4AO5C4E4R4O4E4R4":C="T150O2L8C4C4C4C4C4C4C4C4":PLAY A,B,C
301 IFINKEY()GOTO90ELSEIFSOUND()GOTO301
302 D="T150O5L8C4R8O4GR8E4R8ABA+A4.R4":E="T150O4L8A4R8ER8C4R8FGF+F4.R4":F="T150O2L8CO3CCO3CCO3CCO3CFO3CFO3CFO3CFO3C":PLAY D,E,F
303 IFINKEY()GOTO90ELSEIFSOUND()GOTO303
304 G="T150O4L8G2O5EGA4FG4ECDO4B4":H="T150O4L8E2O5CEF4DE4CO4ABG4":I="T150O2L8CO3CCO3CCO3CCO3CFO3CFO3CGO3GGO3G":PLAY G,H,I
305 IFINKEY()GOTO90ELSEIFSOUND()GOTO305
306 PLAY D,E,F
307 IFINKEY()GOTO90ELSEIFSOUND()GOTO307
308 PLAY G,H,I
309 IFINKEY()GOTO90ELSEIFSOUND()GOTO309
310 J="T150O5L8G4.F#F4D#EO4G#AO5C4O4AO5CD4":R="T150O5L8E4.D#D4CCO4EFA4FAB4":S="T150O2L8CO3CCO3CCO3CCO3CA4A4A4A4":PLAY J,R,S
311 IFINKEY()GOTO90ELSEIFSOUND()GOTO311
312 PLAY "T150O5L8G4.F#F4D#EO6C4C4C4R4","T150O5L8E4.D#D4CCO5A4A4A4R4","T150O2L8CO3CCO3CCO3CCO3CC4C4C4C4"
313 IFINKEY()GOTO90ELSEIFSOUND()GOTO313
314 PLAY J,R,S
315 IFINKEY()GOTO90ELSEIFSOUND()GOTO315
316 PLAY "T150O5L8G4.F#F4D#EO5D#4D4C4R4","T150O5L8E4.D#D4CCC4B4A4R4","T150O2L8CO3CCO3CCO3CCO3CC4C4C4C4"
317 IFINKEY()GOTO90ELSEIFSOUND()GOTO317
318 M="T150O5L8CCCCDECO4AG2R2":N="T150O4L8AAAABO5CO4AFE2R2":O="T150O2L8CO3CCO3CCO3CCO3CGO3GGO3GGO3GGO3G":PLAY M,N,O
319 IFINKEY()GOTO90ELSEIFSOUND()GOTO319
320 P="T150O5L8CCCCDER4C2R2":Q="T150O4L8AAAABO5CR4A2R2":PLAY P,Q,O
321 IFINKEY()GOTO90ELSEIFSOUND()GOTO321
322 PLAY M,N,O
323 IFINKEY()GOTO90ELSEIFSOUND()GOTO323
324 PLAY A,B,C
325 IFINKEY()GOTO90ELSEIFSOUND()GOTO325
326 PLAY D,E,F
327 IFINKEY()GOTO90ELSEIFSOUND()GOTO327
328 PLAY G,H,I
329 IFINKEY()GOTO90ELSEIFSOUND()GOTO329
330 PLAY D,E,F
331 IFINKEY()GOTO90ELSEIFSOUND()GOTO331
332 PLAY G,H,I
333 IFINKEY()GOTO90ELSEIFSOUND()GOTO333
334 PLAY "T150O5L8ECO4GG#A2O5F4F4O4A2","T150O4L8O5CO4AEEF2O5D4D4O4F2","T150O2L8C4C4C4C4F4F4F4F4"
335 IFINKEY()GOTO90ELSEIFSOUND()GOTO335
336 PLAY "T150O4L8AO5A4A4A4GFECO4AG4R4","T150O4L8FO5F4F4F4EDCO4AFE4R4","T150O2L8F4F4F4F4C4C4C4C4"
337 IFINKEY()GOTO90ELSEIFSOUND()GOTO337
338 PLAY "T150O5L8ECO4GG#A2O5F4F4O4B2","T150O4L8O5CO4AEEF2O5D4D4O4G2","T150O2L8C4C4C4C4G4G4G4G4"
339 IFINKEY()GOTO90ELSEIFSOUND()GOTO339
340 PLAY "T150O4L8B4O5F4F4F4EDC4O4AAG4","T150O4L8G4O5D4D4D4O5CO4BA4FFE4","T150O2L8G4G4G4G4C4C4C4C4"
341 IFINKEY()GOTO90ELSEIFSOUND()GOTO341
342 PLAY M,N,O
343 IFINKEY()GOTO90ELSEIFSOUND()GOTO343
344 PLAY P,Q,O
345 IFINKEY()GOTO90ELSEIFSOUND()GOTO345
346 PLAY M,N,O
347 IFINKEY()GOTO90ELSEIFSOUND()GOTO347
348 GOTO300
400 A="T150O4L8C4.CDCDRCDE2R4":B="T150O3L8A4.ABABRABO4C2R4":C="T150O2L8C1C1":PLAY A,B,C
401 IFINKEY()GOTO90ELSEIFSOUND()GOTO401
402 A="T150O4L8C4.CDCDRCDD2R4":B="T150O3L8A4.ABABRABB2R4":PLAY A,B,C
403 IFINKEY()GOTO90ELSEIFSOUND()GOTO403
404 A="T150O4L8CO3BA+AG+GG4F4G4O4C2":B="T150O3L8AGF#FEEE4D4E4A2":PLAY A,B,C
405 IFINKEY()GOTO90ELSEIFSOUND()GOTO405
406 GOTO400
500 PLAY "T150O4L8CEGO5CEG4RG4EG2R8","T150O3L8C4C4C4C4C2G2"
501 IFINKEY()GOTO90ELSEIFSOUND()GOTO501
502 GOTO2
600 PLAY "T150O5L8C2O4G2E4.FE2C1","T150O2L8C2G2C2C2C1"
601 IFINKEY()GOTO90ELSEIFSOUND()GOTO601
602 GOTO2
700 PLAY "T150O4L8B4.O5F4.F4.FEDC4"
701 IFINKEY()GOTO90ELSEIFSOUND()GOTO701
702 GOTO2
800 PLAY "T150O5L16BO6E4."
801 IFINKEY()GOTO90ELSEIFSOUND()GOTO801
802 GOTO2
900 PLAY "T150O5L16EGO6ECDG"
901 IFINKEY()GOTO90ELSEIFSOUND()GOTO901
902 GOTO2
```

## 実行方法と全キー操作

### 起動と選曲

1. プログラムをIchigoJamへ転送するか、本体マニュアルの手順で読み込みます。
2. `RUN` を実行します。
3. `VIDEO 9` へ切り替わり、7項目のメニューが表示されます。
4. 数字の `1`～`7` を押して曲を選択し、すぐにキーを離します。

13行はキーが押されている間待ち続け、14行で新しい入力を待ちます。15行で数字 `1`～`7` 以外だった場合は16行から入力待ちへ戻るため、それ以外のキーは選曲に使えません。

### キー一覧

| 状態 | キー | 動作 |
|---|---|---|
| メニュー | `1`～`7` | 対応する曲・効果音を再生 |
| メニュー | その他のキー | 選曲せず、入力待ちへ戻る |
| 再生中 | 任意のキー | 引数なしの `PLAY` で停止し、メニューへ戻る |
| 短い曲・効果音の自然終了時 | 操作不要 | 自動でメニューへ戻る |

`ANY KEY=STOP` はプログラムの終了ではありません。QやESCだけを特別扱いするのではなく、**再生待ち中に検出した任意のキー**が停止操作になります。選曲キーを押し続けると、そのキーを停止操作として検出し、すぐメニューへ戻ることがあるため、選曲後はすぐにキーを離してください。

## 曲・声数・ループ構成

| キー | メニュー名 | 開始行 | 声数 | 終了・繰り返し |
|---|---|---:|---:|---|
| `1` | MARIO GROUND | 300行 | 3声 | 300～347行を進み、348行で300行へ戻る。**任意キーで停止するまで無限ループ** |
| `2` | MARIO UNDER | 400行 | 3声 | 400～405行を進み、406行で400行へ戻る。**任意キーで停止するまで無限ループ** |
| `3` | STAGE CLEAR | 500行 | 2声 | 1回再生後、502行でメニューへ |
| `4` | GAME OVER | 600行 | 2声 | 1回再生後、602行でメニューへ |
| `5` | DEATH | 700行 | 1声 | 1回再生後、702行でメニューへ |
| `6` | COIN | 800行 | 1声 | 1回再生後、802行でメニューへ |
| `7` | 1UP | 900行 | 1声 | 1回再生後、902行でメニューへ |

したがって、7曲すべてが3声ではありません。**1・2が3声、3・4が2声、5～7が1声**です。

## MMLと曲構成の解説

### このソースで使う主なMML

| 指定 | 意味・使用例 |
|---|---|
| `T150` | テンポ150。すべての曲データに指定 |
| `O2`～`O6` | オクターブ指定 |
| `L8` / `L16` | 以後の基本音符長を8分音符 / 16分音符に設定 |
| `C4`、`E2`など | 個別の音符長指定 |
| 音符に付く`.` | 付点音符にする指定。例：`G4.` |
| `R` | 休符。例：`R4`、`R8` |
| `#` / `+` | 半音上げる指定。例：`F#`、`A+` |
| `PLAY A,B,C` | 3つのMML文字列による3声再生 |
| `SOUND()` | 再生状態の確認。各曲の終了待ちに使用 |

### MARIO GROUND

300～347行で、文字列変数を使うセクションと、MMLを直接 `PLAY` に渡すセクションを順次再生します。多くの箇所で `PLAY A,B,C` のように3つの引数を使う3声構成です。

- 300・302・304行：変数 `A`～`I` にMMLを設定して再生
- 306・308行：設定済みの `D`～`I` を再利用
- 310～317行：`J`、`R`、`S` と直接指定のMMLによるセクション
- 318～347行：さらに変数と直接指定を組み合わせて曲を展開
- 348行：`GOTO300` により先頭へ戻る

各セクションの後には `IFINKEY()...ELSEIFSOUND()...` があるため、キー停止を確認しながら、再生中はそのセクションの終了を待ちます。

### MARIO UNDER

400・402・404行で3声を再生します。402行と404行では `A`、`B` を新しいフレーズへ更新し、ベースの `C` は400行で設定した値を使います。406行の `GOTO400` で無限ループします。

### STAGE CLEAR以降

- 500行：`PLAY` に2つの文字列を渡す2声のSTAGE CLEAR
- 600行：2つの文字列による2声のGAME OVER
- 700行：1つの文字列による1声のDEATH
- 800行：`L16` を含む1声のCOIN
- 900行：`L16` を含む1声の1UP

これらは自然終了すると90行を通らず、それぞれ502・602・702・802・902行から直接2行のメニュー表示へ戻ります。

## ANY KEY STOPの正確な動作

例えば301行は、次の役割を1行にまとめています。

```basic
301 IFINKEY()GOTO90ELSEIFSOUND()GOTO301
```

1. `INKEY()` があれば90行へ進みます。
2. キーがなく、まだ `SOUND()` が再生中なら301行で待ちます。
3. キーがなく、自然終了していれば次の行へ進みます。

90～91行は次のとおりです。

```basic
90 PLAY
91 GOTO2
```

つまり、**引数なしの `PLAY` で現在の再生を停止し、`GOTO2` でメニューを再表示**します。`END` はありません。

停止後にメニューへ戻ると、13行がキーを離すまで待ちます。これにより、停止に使ったキーの押し続けがそのまま次の選曲へ使われるのを防いでいます。

## 主要行番号

| 行番号 | 内容 |
|---|---|
| 1行 | タイトルコメント |
| 2～4行 | `VIDEO 9`、画面クリア、タイトルとメニュー色の設定 |
| 5～11行 | 7つのメニュー名 |
| 12行 | `ANY KEY=STOP` の表示 |
| 13～16行 | キー離し待ち、選曲入力、数字以外の除外 |
| 15行 | `GOTO(K-48)*100+200` による300～900行への分岐 |
| 90～91行 | 再生停止とメニュー復帰 |
| 300～348行 | MARIO GROUND。348行で無限ループ |
| 400～406行 | MARIO UNDER。406行で無限ループ |
| 500～502行 | 2声のSTAGE CLEAR |
| 600～602行 | 2声のGAME OVER |
| 700～702行 | 1声のDEATH |
| 800～802行 | 1声のCOIN |
| 900～902行 | 1声の1UP |

## カスタマイズのポイント

### 曲名と分岐先を変える

- メニュー名は5～11行です。
- 分岐は15行の `GOTO(K-48)*100+200` で決まります。
- 現在の対応は `1`→300行、`2`→400行、…、`7`→900行です。

曲を置き換える場合は、メニュー表示、分岐先、曲データの行番号を一致させてください。

### 曲やテンポを変える

各MML文字列に個別の `T150` があります。曲全体のテンポを変えるときは、その曲で使うすべての声・すべてのセクションを確認して変更してください。

声数を変える場合は `PLAY` の引数を編集します。ただし、メロディー、内声、ベースの長さが大きく異なると、次のセクションへ進むタイミングも変わります。

### ループを変える

- MARIO GROUND：348行の `GOTO300`
- MARIO UNDER：406行の `GOTO400`

この2行を変更すればループ構成を変えられます。短い曲側は502・602・702・802・902行の `GOTO2` がメニュー復帰です。

### 変数の再利用に注意

MARIO GROUNDとMARIO UNDERでは、同じ文字列変数を後のセクションで再利用しています。特にMARIO UNDERの402・404行では `A`、`B` だけを更新し、`C` は400行の値を使います。一部分だけを置き換えるときは、後続の `PLAY` がどの変数を参照するかも確認してください。

## 実装上の注意

- `ANY KEY=STOP` は**曲の停止＋メニュー復帰**であり、プログラム終了ではありません。
- メニューで選曲できるのは数字 `1`～`7` だけです。その他のキーは15行の条件を通らず、入力待ちへ戻ります。
- MARIO GROUNDとMARIO UNDERには自然終了がありません。任意キーで停止するまでループします。
- STAGE CLEAR以降は1回でメニューへ戻ります。COINや1UPがすぐにメニューへ戻るのは正常な進行です。
- 曲数は7つですが、声数は一律ではありません。1・2は3声、3・4は2声、5～7は1声です。
- 各セクションの終了待ちでは、キー判定を `SOUND()` 判定より先に行っています。
- `psg_music_box.bas` 自体には接続ピンのコメントがありません。配線は本体マニュアルのPSG出力案内も確認してください。

## 困ったとき

### メニューが表示されない

2行で `VIDEO 9` へ切り替わります。VIDEO 9の画面を表示できる環境と映像接続を確認し、プログラムを再実行してください。

### 数字キーを押しても曲が始まらない／すぐメニューへ戻る

- 15行では、キーコード49～55、つまり数字 `1`～`7` だけを選曲として受け付けます。
- 直前のキーを押したままの場合は、一度すべてのキーを離してください。13行は押下中の間、待ち続けます。
- 選曲キーを押し続けると、再生待ちの `INKEY()` が同じキーを停止操作として検出することがあります。数字キーを押した後はすぐに離してください。
- 数字以外のキーは選曲できません。

### 音が出ない

- GP14とアンプ入力、アンプとスピーカー、共通GNDを確認してください。
- アンプの電源と音量を確認してください。
- 短い効果音は再生後すぐメニューへ戻るため、もう一度該当する数字キーを押して確認してください。

### 曲がいつまでも終わらない

MARIO GROUNDとMARIO UNDERは無限ループです。再生中に何かキーを押すと、90～91行を通ってメニューへ戻ります。

### ANY KEY STOPを押してもプログラムが終了しない

正常な動作です。この停止操作は `END` ではなく、90行の `PLAY` と91行の `GOTO2` によって実装されています。

### COINや1UPがすぐに終わる

どちらも1声の短い効果音で、802・902行からメニューへ戻る構成です。無限リピート機能はありません。

## まとめ

PSG Music Boxは、数字キーによる選曲、最大3声のMML、曲ごとのループ／1回再生、任意キーによるメニュー復帰を短いBASICコードにまとめたプログラムです。

重要な構成は、**1・2が3声の無限ループ、3・4が2声、5～7が1声、全曲T150、ANY KEY STOPが `PLAY` による停止と `GOTO2` によるメニュー復帰**です。5～11行と15行を分岐表として読み、300・400・500行以降の各曲を置き換えれば、独自のサウンドメニューへカスタマイズできます。

## 参考リンク

- [tomos2027/IchigoJam-RP2040Zero](https://github.com/tomos2027/IchigoJam-RP2040Zero)
- [psg_music_box.bas（対象リビジョン）](https://github.com/tomos2027/IchigoJam-RP2040Zero/blob/adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86/examples/psg_music_box.bas)
- [psg_music_box.bas raw（対象リビジョン）](https://raw.githubusercontent.com/tomos2027/IchigoJam-RP2040Zero/adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86/examples/psg_music_box.bas)
- [MANUAL_JA.md（対象リビジョン）](https://github.com/tomos2027/IchigoJam-RP2040Zero/blob/adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86/MANUAL_JA.md)
