# 【IchigoJam】WS.LEDからNEO.*へ──8個のWS2812アニメーションを新コマンドで書き直す

**Qiitaタグ案：** `IchigoJam` `RP2040` `WS2812B` `NeoPixel` `BASIC`

## はじめに

IchigoJam-RP2040ZeroでWS2812Bを制御する場合、これまでの `WS.LED` に加えて、より直感的にLEDを操作できる `NEO.*` コマンドが使えます。

この記事では、8個のWS2812で7種類のアニメーションを表示する既存プログラム **`ws2812_out11_variations.bas`** を、**NEOコマンドだけで書き直す方法**を紹介します。

単に命令を置き換えるだけでなく、次の点も元コードに合わせます。

- 全7パターンの表示内容
- 全136フレームの色とLED位置
- 各フレームの `WAIT`
- 起動時とパターン切り替え時の送信タイミング

対象のハードウェアは変えず、**GP7に接続した8個のWS2812**を使用します。

## 変換後のプログラム

今回作成するのは、次のファイルです。

```text
ws2812_out11_variations_neo.bas
```

LED制御には次のNEOコマンドを使用します。

- `NEO.SETUP`
- `NEO.PIXEL`
- `NEO.STRIP`
- `NEO.ROTATELEFT`
- `NEO.REFRESH`

`WS.LED`、`WS.MODE`、`WS.PUT`、`NEOSCROLL.*` は使用しません。

## 元のプログラム

変換元は、IchigoJam-RP2040Zeroのexamplesにある次のコードです。なお、同フォルダでは変換元を `ws2812_out11_variations_wsled.bas` というファイル名で保存しています。

- [ws2812_out11_variations.bas](https://github.com/tomos2027/IchigoJam-RP2040Zero/blob/adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86/examples/ws2812_out11_variations.bas)
- [NEO.* / NEOSCROLL.* 詳細マニュアル](https://github.com/tomos2027/IchigoJam-RP2040Zero/blob/adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86/docs/NEO_JA.md)

このプログラムは、次の7パターンを自動で繰り返します。

| P | アニメーション |
|---:|---|
| 0 | 全LEDを緑・赤・青の順に点滅 |
| 1 | 赤いランニングライト |
| 2 | 2個の尾を持つ赤いコメット |
| 3 | 6色のレインボーフロー |
| 4 | 中央から左右へ広がる青い波 |
| 5 | 赤と青の交互点灯 |
| 6 | 赤の階段状フェード |

## 配線はそのまま使える

出力ポートは、元コードの実装に合わせて **11＝GP7** とします。

| WS2812B側 | 接続先 |
|---|---|
| DIN | レベルシフタを介してGP7 |
| 5V | 容量に余裕のある5V電源 |
| GND | 5V電源とRP2040-ZeroのGNDと共通 |

```text
RP2040-Zero GP7
        │
   レベルシフタ
        │
   WS2812B DIN
```

GP7はSDカード検出と共有しています。ポート11への送信はSDON中にブロックされるため、**SDOFFの状態で実行してください。**

元コードの先頭には古い `OUT5 (GP22)` というコメントがありますが、実際の出力はGP7です。NEO版でも配線はGP7のまま変えません。

## WS.LED版の仕組み

元のプログラムは、LED1個につき配列を3要素使い、GRBの順で色を保持しています。

| 配列 | 色 |
|---|---|
| `[LED番号×3]` | G：緑 |
| `[LED番号×3+1]` | R：赤 |
| `[LED番号×3+2]` | B：青 |

8個分なので `[0]`～`[23]` を使います。

例えば、LED `I` を赤くする場合は次のように書きます。

```basic
[I*3]=0:[I*3+1]=B:[I*3+2]=0
WS.LED 11,8
```

この `B` は青ではなく、基本輝度を表すBASIC変数です。初期値は `40` です。

また、元コードには行番号のない `G=11` があります。

```basic
40 CLV
G=11
50 WS.LED G,8
```

さらに、`WS.LED G,8` と `WS.LED 11,8` が混在しています。`G=11` には行番号がないため、元コードを番号付きプログラムとして転記する際も注意が必要です。NEO版ではこれらを整理し、初期化と出力先を `NEO.SETUP 11,8` に統一します。

## NEO版の基本形

NEO版の初期化は次のとおりです。

```basic
40 CLV
50 NEO.SETUP 11,8
55 NEO.STRIP 0,7,0,1:NEO.REFRESH
60 B=40
70 P=0
```

`NEO.SETUP 11,8` で、ポート11、8個のLEDを指定します。

55行は起動時の黒画面を1回送信しています。元コードにも、起動直後の `WS.LED` による初期送信があるため、そのタイミングを再現しています。

## 命令の置き換え表

| 処理 | WS.LED版 | NEO版 |
|---|---|---|
| 出力設定 | ポート用変数と配列を準備 | `NEO.SETUP 11,8` |
| 全LED消去 | `FOR J=0 TO 23:[J]=0:NEXT` | `NEO.STRIP 0,7,0,1` |
| 1LEDを赤にする | `[I*3+1]=B` | `NEO.PIXEL I,B,0,0,1` |
| 全LEDを赤にする | 8個分の配列へ赤を設定 | `NEO.STRIP 0,7,B,0,0,1` |
| LEDへ送信 | `WS.LED 11,8` | `NEO.REFRESH` |
| 色を流す | 全LEDの色を再計算 | `NEO.ROTATELEFT` など |

NEOのR,G,B個別指定は、その名前のとおり **赤・緑・青の順**です。WS.LEDのGRB配列とは順番が異なるため、単純に値の位置だけを置き換えないようにします。

## Before／Afterで見る書き換え

### 1. 全LEDを消去する

WS.LED版では、24個の配列要素をすべて0にします。

```basic
FOR J=0 TO 23:[J]=0:NEXT
```

NEO版では、LED0～7へ黒を一括設定できます。

```basic
NEO.STRIP 0,7,0,1
```

この形式の `0` はRGB555のパック色0、すなわち黒です。最後の `1` は送信抑制の `disable=1` です。

メインループの100行では、元コードも配列を消去するだけで送信していません。そのためNEO版でも `NEO.REFRESH` を付けず、**バッファだけを消去**しています。

```basic
100 NEO.STRIP 0,7,0,1
```

これで、パターンの切り替わりに余分な黒画面を送信しません。

### 2. 全LEDを赤くする

WS.LED版は、各LEDの赤成分を配列へ設定して送信します。

```basic
FOR I=0 TO 7:[I*3+1]=B:NEXT
WS.LED 11,8
```

NEO版は `NEO.STRIP` で一括指定できます。

```basic
NEO.STRIP 0,7,B,0,0,1
NEO.REFRESH
```

`NEO.STRIP 0,7,B,0,0,1` は、次の意味です。

```text
LED 0～7を、R=B、G=0、B=0に設定し、まだ送信しない
```

続く `NEO.REFRESH` で、設定した内容を1回送信します。

### 3. 1個だけ点灯する

WS.LED版のランニングライトは、全体を消してから1個だけ赤くします。

```basic
FOR J=0 TO 23:[J]=0:NEXT
[I*3+1]=B
WS.LED 11,8
```

NEO版は次のように書き換えられます。

```basic
NEO.STRIP 0,7,0,1
NEO.PIXEL I,B,0,0,1
NEO.REFRESH
```

`NEO.PIXEL` は位置を0始まりで指定します。今回は8個なので、有効範囲は0～7です。

### 4. コメットの尾を描く

元コードでは、ヘッド、1/2の明るさの尾、1/4の明るさの尾を配列へ設定します。

```basic
[I*3+1]=B
[((I+7)%8)*3+1]=B/2
[((I+6)%8)*3+1]=B/4
WS.LED 11,8
```

NEO版は、同じ位置を `NEO.PIXEL` で指定します。

```basic
NEO.PIXEL I,B,0,0,1
NEO.PIXEL (I+7)%8,B/2,0,0,1
NEO.PIXEL (I+6)%8,B/4,0,0,1
NEO.REFRESH
```

3回の `NEO.PIXEL` すべてに `disable=1` を付けているため、描画のたびに送信は行われません。最後の `NEO.REFRESH` で1フレーム分をまとめて送信します。

## disable=1とNEO.REFRESHが重要な理由

NEOの描画コマンドは、既定では呼び出すたびにLEDへ送信します。

例えば、コメットの3カ所を自動送信で描くと、次の途中状態まで表示されます。

1. ヘッドだけを送信
2. ヘッドと1つ目の尾を送信
3. ヘッドと2つ目の尾を送信

これでは送信回数が増え、ちらつきの原因にもなります。

そこで、複数のLEDを変更するときは、次の手順にします。

```text
disable=1でバッファを変更
        ↓
必要なLEDをすべて変更
        ↓
NEO.REFRESHで1回だけ送信
```

元の `WS.LED` 版が、配列へ書き込んでから1フレーム分を一括送信していた動作と同じです。

## レインボーは単純な回転だけでは一致しない

最も注意が必要なのが、P3のレインボーフローです。

### 元コードの色遷移

元コードは、6色のパレットを使い、フレーム `S` とLED位置 `I` から次の色番号を求めています。

```basic
H=(S+I)%6
```

6色は次の順番です。

| H | 色 |
|---:|---|
| 0 | 赤 |
| 1 | 黄 |
| 2 | 緑 |
| 3 | シアン |
| 4 | 青 |
| 5 | マゼンタ |

`S` が1つ進むと、各LEDの色番号も1つ進みます。見た目の色は左へ移動するため、`NEO.ROTATELEFT` を使いたくなります。

### 6色と8LEDの境界問題

しかし、8個のバッファをそのまま左回転するだけでは、元の色系列になりません。

LEDは8個ですが、色周期は6です。左回転では右端に回転前のLED0の色が入りますが、元コードの右端は `H=(S+7)%6` で計算されるため、回転前のLED0とは限りません。

そこでNEO版では、回転後に右端のLED7だけを設定し直しています。

```basic
392 NEO.ROTATELEFT 1,0,7,1
393 H=(S+2)%6:I=7:GSB 700
```

右端へ入る色は、次のフレームの計算から求められます。

```text
(S+1+7)%6 = (S+2)%6
```

`NEO.ROTATELEFT 1,0,7,1` の最後の `1` も送信抑制です。回転と右端の修正を終えてから、次のフレームとしてまとめて送信します。

### NEO.REFRESHをループ先頭に置く理由

P3のループは次の順序です。

```basic
372 FOR T=1 TO 4
374 FOR S=0 TO 5
376 NEO.REFRESH
390 WAIT 15
392 NEO.ROTATELEFT 1,0,7,1
393 H=(S+2)%6:I=7:GSB 700
395 NEXT
396 NEXT
```

1回の処理は、次のようになっています。

1. 現在のフレームを `NEO.REFRESH` で送信
2. `WAIT 15` で表示時間を確保
3. 次のフレームをバッファで準備
4. 次のループへ進む

最後のループでも次の初期画面をバッファで準備しますが、送信はしません。これにより、**24フレームと24回の `WAIT 15`** を元コードどおりに保てます。

初期送信と各ループ末尾の両方で `NEO.REFRESH` すると、25回目の送信が発生するため注意が必要です。

## NEO版の全ソースコード

以下が `ws2812_out11_variations_neo.bas` の全コードです。

```basic
10 '=== WS2812 X8 OUT11 NEO VERSION ===
20 '8 LED / GP7 = PORT11 / SDOFF
30 'NEO COLOR ORDER: R,G,B
40 CLV
50 NEO.SETUP 11,8
55 NEO.STRIP 0,7,0,1:NEO.REFRESH
60 B=40
70 P=0
100 NEO.STRIP 0,7,0,1
110 IF P=0 GSB 200
120 IF P=1 GSB 250
130 IF P=2 GSB 300
140 IF P=3 GSB 350
150 IF P=4 GSB 400
160 IF P=5 GSB 450
170 IF P=6 GSB 500
180 P=P+1
190 IF P=7 P=0
195 GOTO 100
200 'P0: BLINK ALL (G,R,B)
210 FOR C=0 TO 2
220 FOR T=1 TO 2
230 IF C=0 NEO.STRIP 0,7,0,B,0,1
231 IF C=1 NEO.STRIP 0,7,B,0,0,1
232 IF C=2 NEO.STRIP 0,7,0,0,B,1
233 NEO.REFRESH
234 WAIT 30
236 NEO.STRIP 0,7,0,1:NEO.REFRESH
240 WAIT 30
242 NEXT
244 NEXT
246 RTN
250 'P1: RUNNING LIGHT
260 FOR T=1 TO 3
270 FOR I=0 TO 7
272 NEO.STRIP 0,7,0,1
274 NEO.PIXEL I,B,0,0,1
276 NEO.REFRESH
278 WAIT 10
280 NEXT
282 NEXT
284 RTN
300 'P2: COMET (HEAD + TAIL)
310 FOR T=1 TO 3
320 FOR I=0 TO 7
322 NEO.STRIP 0,7,0,1
324 NEO.PIXEL I,B,0,0,1
326 NEO.PIXEL (I+7)%8,B/2,0,0,1
328 NEO.PIXEL (I+6)%8,B/4,0,0,1
330 NEO.REFRESH
332 WAIT 12
334 NEXT
336 NEXT
338 RTN
350 'P3: RAINBOW FLOW (6 COLORS)
352 FOR I=0 TO 7
354 H=I%6:GSB 700
356 NEXT
372 FOR T=1 TO 4
374 FOR S=0 TO 5
376 NEO.REFRESH
390 WAIT 15
392 NEO.ROTATELEFT 1,0,7,1
393 H=(S+2)%6:I=7:GSB 700
395 NEXT
396 NEXT
398 RTN
400 'P4: SYMMETRIC WAVE (BLUE)
410 FOR T=1 TO 3
420 FOR K=0 TO 3
422 NEO.PIXEL 3-K,0,0,B,1:NEO.PIXEL 4+K,0,0,B,1
424 NEO.REFRESH
426 WAIT 20
428 NEXT
430 FOR K=0 TO 3
432 NEO.PIXEL 3-K,0,0,0,1:NEO.PIXEL 4+K,0,0,0,1
434 NEO.REFRESH
436 WAIT 20
438 NEXT
440 NEXT
442 RTN
450 'P5: ALTERNATE BLINK (RED/BLUE)
460 FOR T=1 TO 6
470 FOR I=0 TO 3
472 NEO.PIXEL I*2,B,0,0,1
474 NEO.PIXEL I*2+1,0,0,B,1
476 NEXT
478 NEO.REFRESH
480 WAIT 20
482 NEO.STRIP 0,7,0,1
484 FOR I=0 TO 3
486 NEO.PIXEL I*2,0,0,B,1
488 NEO.PIXEL I*2+1,B,0,0,1
490 NEXT
492 NEO.REFRESH
494 WAIT 20
496 NEXT
498 RTN
500 'P6: BREATHING (RED FADE)
510 FOR S=5 TO 40 STEP 5
520 NEO.STRIP 0,7,S,0,0,1
530 NEO.REFRESH
540 WAIT 6
550 NEXT
560 FOR S=35 TO 0 STEP -5
570 NEO.STRIP 0,7,S,0,0,1
580 NEO.REFRESH
590 WAIT 6
600 NEXT
610 RTN
700 'SET PIXEL I TO RAINBOW COLOR H
710 IF H=0 NEO.PIXEL I,B,0,0,1
720 IF H=1 NEO.PIXEL I,B,B,0,1
730 IF H=2 NEO.PIXEL I,0,B,0,1
740 IF H=3 NEO.PIXEL I,0,B,B,1
750 IF H=4 NEO.PIXEL I,0,0,B,1
760 IF H=5 NEO.PIXEL I,B,0,B,1
770 RTN
```

## 実行方法

1. GP7・5V・GNDを配線し、LEDへ給電します。
2. SDON中なら `SDOFF` を実行します。
3. NEO版のプログラムを読み込み、`RUN` を実行します。
4. P0からP6まで順に表示され、再びP0へ戻ります。
5. 中断する場合は、ファームウェアのESCによる実行中断を使用します。中断時のLED表示は保持されるため、消灯する場合はダイレクトモードで `NEO.STRIP 0,7,0` を実行してください。

キー入力によるパターン選択や一時停止の処理はありません。

## 検証結果

元コードとNEO版のフレームを比較した結果は次のとおりです。

| パターン | フレーム数 | 比較結果 |
|---|---:|---|
| P0：全点灯 | 12 | 一致 |
| P1：ランニングライト | 24 | 一致 |
| P2：コメット | 24 | 一致 |
| P3：レインボー | 24 | 一致 |
| P4：左右対称の波 | 24 | 一致 |
| P5：交互点灯 | 12 | 一致 |
| P6：フェード | 16 | 一致 |
| **合計** | **136** | **すべて一致** |

確認したのは、LEDの色と位置だけではありません。

- 起動時の黒送信1回を含む送信系列
- 各パターンの送信回数
- パターン間の移行
- P6から次のP0への移行
- 各フレームの `WAIT`
- NEOコマンドの引数とLED位置の範囲

これらも元コードと一致することを確認しています。

ただし、この検証はコードとフレームモデルによるもので、実機での表示確認ではありません。色の比較は、NEOのRGB555へ量子化される前の論理色で行っています。

## NEO版ならではの注意点

### 色はRGB555へ量子化される

WS.LED版は、配列へ0～255のGRB値を直接設定します。

NEOの色は内部でRGB555として扱われ、各成分は5ビットになります。そのため、元の8ビットカラーとは、表示される輝度や色がわずかに異なる場合があります。

今回のコードでは `NEO.RGB()` を使わず、`NEO.PIXEL` と `NEO.STRIP` のR,G,B個別指定を使っています。それでも内部の色形式はRGB555です。

### NEOの設定はCLVでリセットされない

`NEO.SETUP` のポートとLED数は、`CLV` だけでは初期状態へ戻りません。

そのため、このプログラムでは毎回必ず次を実行しています。

```basic
50 NEO.SETUP 11,8
```

前に別のNEOプログラムを実行していた場合でも、ポート11・8LEDを明示できます。

### バッファをほかの命令と共有する

NEOコマンドは、NEOSCROLLと同じNEO系専用バッファを共有します。標準 `WS.LED` が読み込むBASIC配列とは独立しています。

別の描画コマンドと混在させると、最後に書き込んだ内容で上書きされます。このプログラムではNEOだけを使い、バッファの用途を統一しています。

## まとめ

WS.LED版からNEO版への変換では、次のことが分かりました。

- 全LEDの変更は `NEO.STRIP` で短く書ける
- 1LEDの変更は `NEO.PIXEL` が分かりやすい
- `disable=1` と `NEO.REFRESH` で、WS.LEDと同じ一括送信を実現できる
- 色の回転は `NEO.ROTATELEFT` で表現できる
- ただし、6色×8LEDの境界と送信タイミングには補正が必要

配列の添字を意識したコードから、LEDの位置や範囲を直接指定するコードへ書き換えられます。NEO版を改造するときも、「色を変える処理」と「LEDへ送信する処理」を分けて考えると、元のアニメーションを保ちやすくなります。

## 参考リンク

- [IchigoJam-RP2040Zero](https://github.com/tomos2027/IchigoJam-RP2040Zero)
- [元の ws2812_out11_variations.bas](https://github.com/tomos2027/IchigoJam-RP2040Zero/blob/adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86/examples/ws2812_out11_variations.bas)
- [NEO.* / NEOSCROLL.* 詳細マニュアル](https://github.com/tomos2027/IchigoJam-RP2040Zero/blob/adbd9cd46bc22c4ab5fb35d8b1e23be76bd7eb86/docs/NEO_JA.md)
- [IchigoJam-RP2040Zero ユーザーマニュアル](https://github.com/tomos2027/IchigoJam-RP2040Zero/blob/main/MANUAL_JA.md)
