# SmokeProof

SmokeProofは，PDFビューアー（`smokeproof`，macOSでは`SmokeProof.app`も）とコマンドラインツール
（`sptool`）の一式である．[MuPDF](https://mupdf.com/)のフォークである．組版したPDFの校正のための
もので，ページボックス，文字1つずつの枠，新旧の版の切り替え，フォント，描画命令，印刷用の
チェックを調べる機能を持つ．表示と出力は日本語と英語に対応する．

SmokeProofは，バージョン0.2.7まではBiPDFという名前だった．当時のコマンド`bipdf`と`bitool`は，
いまは`smokeproof`と`sptool`である．`BIPDF_`で始まっていた環境変数は，`SMOKEPROOF_`で始まる．

An English version is in [README.md](README.md).

SmokeProofは，MuPDFの開発元であるArtifex Software, Inc.と提携しておらず，同社の承認を
受けたものでもない．MuPDF自身のREADMEは，このリポジトリに[`README.MuPDF`](README.MuPDF)として
元のまま残してある．

## MuPDFとの違い

SmokeProofはMuPDFにほぼそのまま追従している．いまのところ，違いは次の点である．
改変の完全な一覧は，日付と対象のファイルとともに[`CHANGES.SmokeProof`](CHANGES.SmokeProof)に
ある．

- **FreeType 2.15.0で文字が巨大に描かれない．** FreeType 2.15.0は，一部の変換行列
  （たとえば45°の回転に反転を合わせたもの）を誤って退化した行列とみなし，単位行列に
  置き換える．このFreeTypeにリンクしたMuPDFは，該当する文字を変換しないまま，つまり
  巨大で回転もしない形で描く．SmokeProofはグリフの輪郭を自前で変換するので，この判定の
  影響を受けない．
- **独自の名前とバージョン番号を持つ．** 後述する．
- **書き出すファイルがSmokeProofを名乗る．** SmokeProofが書き出したPDFの`Producer`は
  `SmokeProof 0.5.2 (a fork of MuPDF 1.29.0)`になる．MuPDFが書いたファイルと取り違えない
  ためである．

## PDFの中身を調べる

SmokeProofは，[PDF Analyzer](https://github.com/doraTeX/PDFAnalyzer)にならって，PDFの成り立ちを
調べる機能を持つ．

```sh
sptool inspect commands -a 160,170 document.pdf 3   # ある位置に描かれているもの
sptool inspect check document.pdf                   # 印刷用チェック
sptool inspect fonts -g document.pdf                # フォントと使われたグリフ
sptool inspect glyph -o glyph.svg document.pdf 19 985   # グリフの輪郭
sptool inspect tree document.pdf                    # オブジェクトの構造
sptool inspect search document.pdf TrimBox          # オブジェクトの中の文字列を探す
```

ビューアーでは，`D`キーで解析パネルを開く．パネルのメニューで調べるものを選ぶ．

- **Elements at a point**：ページをクリックすると，その位置に描かれているものが上にある
  ものから順に並び，選んだ要素がページ上で示される．文字の要素ではグリフを選ぶと，
  その輪郭と制御点が表示される．
- **Print checks**と**Fonts of the page**：表示中のページの印刷用チェックとフォント．
- **Structure of the document**：オブジェクトを，節ごとに開いていけるツリーで示す．
- **Search the document**：オブジェクトとコンテンツストリームから文字列を探す．見つかった
  箇所を選ぶと，そのオブジェクトを表示するか，該当のページへ移ってその行を表示する．

詳しくは`man sptool-inspect`を参照．

## 表示と出力の言語

ビューアーの画面は，日本語環境では日本語，それ以外では英語になる．自分で選ぶときは，
起動時に`-L`を付ける．

```sh
smokeproof-gl -L en document.pdf    # 英語
smokeproof-gl -L ja document.pdf    # 日本語
```

`-L`の指定は環境より優先される．指定がないときは，まず`LC_ALL`と`LC_MESSAGES`，次に
システムの設定（macOSでは優先する言語の先頭），最後に`LANG`を見る．

`sptool`の出力も同じ決まりに従う．対象は，コマンドの一覧，使い方の説明，メッセージ，
人が読むための報告（`info`，`sign`，`inspect`など）である．コマンドによっては`-L`を別の
意味で使うので，言語の指定はコマンドの前に置く．

```sh
sptool -L en info document.pdf    # 英語
sptool -L ja draw                 # drawの使い方を日本語で
```

出力をスクリプトで読むときは，実行する環境に左右されないよう`-L en`を付けるとよい．
形式の決まっている出力（XML，PDFのオブジェクト，HTML，文書の文字）は，どちらの言語でも
同じである．ライブラリー自身のメッセージ（`error:`や`warning:`で始まるもの）は，大半が
英語のままである．

## コマンド

| コマンド | 説明 |
|---|---|
| `smokeproof` | ビューアー（`smokeproof-gl`と同じプログラム） |
| `smokeproof-gl` | ビューアー（MuPDFの`mupdf-gl`） |
| `sptool` | コマンドラインツール（MuPDFの`mutool`） |

使い方は，対応するMuPDFのコマンドと同じである．

```sh
smokeproof document.pdf
sptool draw -r 300 -o page-%d.png document.pdf
```

manページも同じ名前で引ける（`man smokeproof`，`man sptool`，`man sptool-draw`）．
使い方の表示とmanページの本文も，`sptool`，`smokeproof-gl`と書いている．

## sptoolの早見

書式は`sptool <コマンド> [オプション] ファイル ...`である．コマンドを引数なしで実行すると
オプションの一覧が出る．詳しくは`man sptool-<コマンド>`を参照．ページの指定は`1,3,5-9`や
`2-N`（`N`は最後のページ）のように書く．

| コマンド | 内容 |
|---|---|
| `draw` | ページを画像（PNG，PNMなど），ベクター形式（SVG，PDF），テキストに変換する |
| `convert` | 同じ変換を，簡単なオプションで行う |
| `clean` | PDFを書き直す．修復，圧縮と展開，不要なオブジェクトの除去，暗号化と解除，ページの抜き出し |
| `merge` | 複数のPDFのページをつないで，新しいPDFを作る |
| `poster` | 大きなページをタイルに分割する |
| `trim` | ページの内容を，指定したページボックスで切り落とす |
| `recolor` | PDFをグレー，RGB，CMYKのいずれかに変換する |
| `bake` | フォームと注釈を，通常のページ内容に焼き込む |
| `create` | コンテンツストリームを書いたテキストファイルからPDFを作る |
| `extract` | PDFからフォントと画像を取り出す |
| `info` | ページが使うフォント，画像などのリソースを列挙する |
| `pages` | ページのボックスと回転を表示する |
| `show` | PDFのオブジェクトとストリームを表示する |
| `inspect` | PDFの中身を調べる（SmokeProof）．上の「PDFの中身を調べる」を参照 |
| `grep` | 文書の文字を検索する |
| `sign` | 電子署名の検証，消去，署名 |
| `audit` | PDFのバイトが何に使われているかを，HTMLで報告する |
| `trace` | ページの描画の呼び出しをXMLで出力する |
| `run` | MuPDFのAPIを使うJavaScriptを実行する |

```sh
# ページを画像やテキストにする
sptool draw -r 300 -o page-%d.png document.pdf        # 全ページを300dpiで
sptool draw -r 300 -o page-%d.png document.pdf 1-2    # 1，2ページだけ
sptool draw -o page3.svg document.pdf 3               # 1ページをSVGに
sptool draw -F txt -o text.txt document.pdf           # テキスト

# 書き直す
sptool clean -gggg -z document.pdf small.pdf          # 不要なものを除いて圧縮
sptool clean -d document.pdf readable.pdf             # 展開する（エディターで読むため）
sptool clean document.pdf part.pdf 2-3                # 2，3ページだけ残す
sptool merge -o all.pdf a.pdf b.pdf 1-3               # a.pdfのあとにb.pdfの1〜3ページ
sptool trim -b TrimBox -o trimmed.pdf document.pdf    # TrimBoxで切り落とす
sptool recolor -c gray -o gray.pdf document.pdf       # グレースケールに

# 調べる
sptool info -F document.pdf                           # フォント
sptool pages document.pdf                             # ページボックス
sptool show document.pdf trailer                      # trailer
sptool show document.pdf pages/1                      # 1ページのオブジェクト
sptool show -b document.pdf 14                        # オブジェクト14のストリーム（展開して）
sptool grep -n pattern document.pdf                   # 文字の検索（ページ番号つき）
sptool extract document.pdf                           # フォントと画像を，いまのフォルダーに
```

## ビューアー

```sh
smokeproof [オプション] 文書 [ページ]
```

文書を指定せずに起動すると，ファイルを選ぶ画面になる．

| オプション | 意味 |
|---|---|
| `-p password` | 文書のパスワード |
| `-r dpi` | 表示の解像度 |
| `-b box` | 起動時からページボックスを線で表示する．`all`，`TrimBox`，`CropBox`，`BleedBox`，`ArtBox`，`MediaBox` |
| `-P` | 起動時からページを原寸で表示する（`P`キーと同じ） |
| `-O` | 新旧の比較のパネルを最初から出す（`O`キー）．パネルを出さなくても新旧は比べられる（`Tab`を参照） |
| `-D ppi` | 原寸表示に使うディスプレイの画素密度（ppi）．実測した値があるときに指定する |
| `-c profile` | ディスプレイのICCプロファイル |
| `-A level` | アンチエイリアスの段階．0（なし）〜8．9と10は平滑化をせず，ピクセルの中心が覆われたとき，または一部でも覆われたときに塗る |
| `-I` | 色を反転して起動する |
| `-B color`，`-C color` | 色味をつけた表示の黒と白．16進で指定（既定値は`303030`と`FFFFF0`） |
| `-f` | 全画面で起動する |
| `-Y factor` | 画面の部品の拡大率 |
| `-L language` | 画面の言語．`ja`または`en` |
| `-J` | PDFフォームのJavaScriptを無効にする |
| `-W`，`-H`，`-S`，`-U`，`-X` | 電子書籍のレイアウト．ページの幅，高さ，文字サイズ，ユーザーのスタイルシート，文書のスタイルを使わない |
| `-R options` | ページの文章を，電子書籍のように流し込み直して表示する．文字の抽出のオプションを指定する（例：`-R dehyphenate,preserve-images`） |
| `--external-access` | 文書が，自分のあるディレクトリのファイルを外部リソースとして読むことを許す |
| `-T file` | ビューアーで文書に加えた変更を，JavaScriptのスクリプトとしてこのファイルに記録する（`sptool run`用） |
| `-v` | バージョンを表示して終了する |

**ページボックス．**`B`を押すと，ページボックスをページ全体の上に線で表示する．ページを
ボックスの大きさに切り取ることはしない．TrimBoxは緑，CropBoxは黄，BleedBoxは青，ArtBoxは赤，
MediaBoxは黒である．ほかのボックスとぴったり重なるボックスは破線にして，両方の色が見える
ようにする．ページに設定されていないボックスの線は出ない．ページの右のパネルに，表示中の
ボックスの名前，ミリメートルでの大きさ，座標を示す．パネルがページを覆わないよう，
ウィンドウはその分だけ右に広がる（ほかのパネルと同じ．下の「パネル」を参照）．
パネルのボタンか`Esc`キーで，ボックスの線とパネルを消せる．そのあと`B`を押すと，
また「すべて」から始まる．
大きさが規格のものであれば，その名前も示す（`A4`，`ISO B5`，
`JIS B5`，`ISO C5`．横置きには「（横）」を付ける）．A列はISOとJISで同じだが，B列は異なる
（ISO B5は176×250mm，JIS B5は182×257mm）ので，B列の名前には必ずどちらかを付ける．
`sptool inspect check`の出力でも，同じように名前を示す．

**書体．**画面の文字は，和文をサンセリフ，欧文を等幅フォントで表示する．どちらもシステムの
フォントを使う．macOSではヒラギノ角ゴシックとMenlo，WindowsではYu Gothicまたはメイリオと
Consolas，それ以外ではNoto Sans CJKとDejaVu Sans Monoである．見つからないときは，組み込みの
フォントで代用する．

**原寸表示．**`P`を押すと，ページを紙の上と同じ大きさで表示する．ページの10cmが，画面の上でも
10cmになる．大きさは，ディスプレイが自分について報告する寸法から計算する．計算に使った
画素密度は，ウィンドウのタイトルに「原寸（163 ppi）」のように出る．ウィンドウを別の
ディスプレイに移すと，そのディスプレイに合わせ直す．ほかの操作で拡大率を変えると，
原寸表示は終わる．ディスプレイの報告する寸法には1%に満たない程度の誤差がありうるので，
実測した値があるときは`-D`で指定する（画面の横のピクセル数÷横幅のインチ数）．

**文字の入力．**macOSでは，検索欄などの入力欄に，入力メソッドを使って文字を入力できる．
日本語をその場で入力して変換でき，変換中の文字は，カーソルの位置に下線つきで出る．
入力欄の外では，入力メソッドの状態にかかわらず，キーはビューアーの操作になる．`B`や`P`を
押すために英字入力へ切り替える必要はない．

**高解像度の画面．**Retinaディスプレイを持つMacでは，ページと画面の文字を，ディスプレイの
解像度そのままで描画する．環境変数`SMOKEPROOF_NO_HIDPI=1`を設定すると，この動作を止められる．

**表示の設定．**`s`キーで，UIの見た目を決めるパネルが開く．

- 配色：ダーク（既定）かライト．
- 文字の大きさ：11〜24ポイント（既定は15）．ボタン，入力欄，パネルは文字に合わせた大きさに
  なる．ページの大きさは変わらない．
- 欧文の書体と和文の書体：それぞれ，システムにある書体から選ぶ（macOSの場合．ほかの環境では，
  ビューアーが知っているいくつかの書体から選ぶ）．

変更はその場で反映され，ホームディレクトリの`.smokeproof.settings`に保存されて，次の起動でも
使われる（環境変数`SMOKEPROOF_SETTINGS`で別のファイルを指定できる）．パネルの「既定に戻す」で
すべて元に戻る．このファイルを消しても同じである．保存した書体がなくなっているときは，既定の
書体を使う．

**パネル．**ページの右に出るパネルは，解析パネル（`D`），注釈のパネル（`a`，または注釈の
クリック），墨消しのパネル（`R`），表示の設定（`s`），ページボックスのパネル（`B`）である．
どれもページを覆わない．

- ウィンドウは，パネルの幅だけ右に広がる．画面の端を越えるときは，先に左へ寄る．
- ウィンドウの高さがパネルの中身に足りないときは，パネルが下まで見えるように，ウィンドウが
  下に広がる．下に余地がなければ，先に上へ寄る．ページの位置と大きさは変わらず，広がった分の
  高さはページの下に空きとして残る．
- 画面にパネル全体を出す余地がないときは，パネルの上でホイールを回すか，右端の
  スクロールバーで，パネルを送れる．
- パネルのいちばん上のボタン「パネルを閉じる（Esc）」か`Esc`キーで閉じ，ウィンドウは元の
  大きさと位置に戻る．`Esc`を1回押せば，開いているパネルがすべて閉じる．

**マウス．**左ボタンは，リンクをたどる，フォームに入力する，注釈を選ぶ（注釈を選ぶと
注釈のパネルが開く）．中ボタン
（ホイールのボタン）は，ページをつかんで動かす．右ボタンは，文字を選び，ボタンを離したときに
クリップボードにコピーする．Controlを押していると単語単位，ControlとShiftでは行単位で選び，
Shiftでは矩形の範囲を選ぶ．ホイールはスクロールで，Controlキーを押しながら回すと拡大・縮小になる．
パネルの上では，ホイールはパネルを，またはマウスのある欄の中身を送る．
macOSでは，トラックパッドの2本指でもスクロールできる．指を動かした分だけ，ページを，またはパネルの
上ではマウスのある所を送る．Controlキーを押しながらなら拡大・縮小になる．

**キー．**キーの前に数を打つと，それが引数になる．`12g`は12ページへ移り，`150z`は150dpiで
表示し，`3.`は3ページ進む．数を取るキーは`g`，`z`，`m`，`t`，`A`，`<`，`>`で，`space`，`b`，`.`，`,`は
数を繰り返しの回数として取る．以下は入力欄の外でのキーで，入力メソッドの状態にかかわらず働く．

| キー | 動作 |
|---|---|
| **移動** | |
| `space`，`b` | 1画面ぶん進む，戻る（*n*回） |
| `.`またはPage Down，`,`またはPage Up | 次のページ，前のページ（*n*ページ） |
| `g`，`G`，*n* `g` | 最初のページ，最後のページ，*n*ページ |
| 矢印キー，`h` `j` `k` `l` | 少しずつスクロール |
| `m`，`t`，`T` | いまの位置を覚える．覚えた位置を戻る，進む（Alt+←，Alt+→でも同じ） |
| *n* `m`，*n* `t` | しおり*n*に保存する，しおり*n*へ移る |
| **拡大と配置** | |
| `+`，`-` | 拡大，縮小 |
| `z`，*n* `z` | 拡大率を元に戻す．*n* dpiで表示する |
| `W`，`H`，`Z` | 幅に合わせる，高さに合わせる，ページ全体を表示 |
| `w` | ウィンドウをページの大きさに合わせる |
| `f` | 全画面表示 |
| `[`，`]` | 左に回転，右に回転 |
| `B` | ページボックスを線で表示する．すべて，TrimBox，CropBox，BleedBox，ArtBox，MediaBox，なしの順 |
| `X` | 文字と図版の枠を表示する．ページと枠，枠だけ，なしの順．文字の並び方を見るためのもので，文字1つずつに枠が付く．右側にパネル「文字と図版の枠」が出て，線の色の意味と数を示す．文字の枠は青（ボディー）と紅（インク境界），画像は緑，図形（パス）は橙．ボディーは，ファイルが持つ値から取る．字送りの方向は，位置も幅もファイルの値そのもの（字幅`W`／`DW`．字間に足したアキは含まない．縦書きモードのフォントでは`W2`／`DW2`の字送りと縦組みの原点）．行送りの方向は文字ごとの値がPDFにないので，フォントごとに決める．和文のフォント（文字コレクションがそう示すか，ページの中でそのフォントが和文の文字に使われている）は全角の枠で，`DW2`があればその値，なければフォント記述子の`Ascent`と`Descent`（その差が全角のとき），どちらもなければ上0.88・下0.12．ほかのフォント（欧文）も高さは1em，つまり文字サイズと同じにする（`Ascent`と`Descent`は，ファイルによってアセンダーラインだったり行送り用の値だったりして，0.9〜1.6emとまちまちなので，高さには使わない）．その1emをベースラインに対してどこに置くかは，埋め込まれたフォントが`OS/2`表を持ち，タイポグラフィ上のアセンダーとディセンダーの差が1emならその値，そうでなければ`Ascent`と`Descent`の比で上下に分ける．どちらで置いたかはパネルに書体の数で示す．接しているボディーは線を共有し，字間が空いていれば線が2本になる．拡大・回転に追従し，`Tab`で新旧を切り替えれば枠も切り替わる |
| `K` | 枠を表示しているとき：文字の枠を，ボディー，インク境界（グリフがインクを置く範囲），両方，の順に切り替える．最初はボディー |
| `V` | 枠を表示しているとき：図形（パス）の枠を出す／しまう．罫線の多いページでは数が多いので，最初は出さない |
| `P` | ページを原寸（紙の上と同じ大きさ）で表示する．もう一度押すと元の拡大率に戻る |
| **検索** | |
| `/`，`?` | 前方へ検索，後方へ検索 |
| `n`，`N` | 次の一致，前の一致 |
| `Esc` | ウィンドウだけの状態に戻る．検索を消し，注釈の選択を外し，右のパネル，ページボックスの表示，文字と図版の枠を閉じる |
| **パネルと情報** | |
| `F1` | ヘルプ |
| `i` | 文書の情報 |
| `o` | 目次 |
| `D` | 解析パネル（SmokeProof）．もう一度押すと閉じる |
| `a`，`R` | 注釈のパネル，墨消しのパネル．もう一度押すと閉じる |
| `s` | 表示の設定（ダークとライト，書体，文字の大きさ）（SmokeProof）．もう一度押すと閉じる |
| `u` | 取り消しの履歴 |
| `Y` | レイヤー |
| `L`，`F` | リンクを強調，フォームのフィールドを強調 |
| `x` | マウスの座標を表示 |
| <code>&#96;</code>または`F12` | JavaScriptのコンソール |
| **色** | |
| `I` | 色の反転 |
| `C` | 色味をつけた表示 |
| `E` | ICCカラーマネジメント |
| `e` | 特色のエミュレーション |
| `A`，*n* `A` | アンチエイリアスの入・切．段階を*n*にする |
| **ファイル** | |
| `r` | 文書を読み込み直す（ファイルが更新されたあとに使う）．表示中のページ，履歴，マークはそのまま |
| `Tab` | 更新されたファイルを`r`で読み込み直したあと：最初に開いた版（旧）と今の版（新）を，同じ位置・倍率・回転で交互に表示する．すばやく切り替えると，変わった箇所が動いて見える．最初の`Tab`で右側にパネル「新旧の比較」が出て，いま表示しているのが「新」か「旧」かを示す（ページの上には何も出さない）．`Esc`で新に戻る．`r`で読み込み直すと新だけが最新になり，旧は入れ替わらない．比べる相手を変えるには，いったん終了して開き直す．オプションは要らない（0.3.15までは`-O`が必要だった）．ビューアーは開いたときのファイルの写しをキャッシュに置き（下の「おおもとの版」を参照），読み込み直してファイルが変わっていたときにだけ，それを開く |
| `O` | 新旧の比較のパネルを出す／しまう．しまうと新の版に戻る．出しているかどうかは設定ファイルに保存される |
| `S` | 保存（PDFのみ） |
| `q` | 終了 |
| `<`，`>`，*n* `<` | 電子書籍の文字を小さく，大きく．大きさを*n*にする |
| `c` | 電子書籍で，文書のスタイルシートとユーザーのスタイルシートの有効・無効を順に切り替える |

入力欄（検索欄，フォーム，注釈，ファイル名）の中では，次のキーが使える．

| キー | 動作 |
|---|---|
| 矢印キー，Home，End | カーソルを動かす．Shiftを押していると選択する |
| Control+←，Control+→ | 単語単位で動かす |
| Control+A，Control+E | 先頭へ，末尾へ |
| Control+W | カーソルの前の単語，または選択範囲を消す |
| Control+U | すべて消す |
| Control+C，Control+X，Control+V | コピー，切り取り，貼り付け（システムのクリップボード） |
| Return，`Esc` | 確定（複数行の欄では改行），取り消し |

macOSでは，キーはまず入力メソッドに渡る．入力メソッドが自分で使うキー（SKKのControl+Jなど）は，
入力メソッドでの働きをする．

**環境変数．**

| 変数 | 意味 |
|---|---|
| `LC_ALL`，`LC_MESSAGES`，`LANG` | `-L`を指定しないときの言語（上の「表示と出力の言語」を参照） |
| `SMOKEPROOF_NO_HIDPI=1` | Retinaディスプレイの解像度そのままでの描画をしない |
| `SMOKEPROOF_NO_IME=1` | 入力メソッドを使わない．キーはビューアーにだけ渡る |
| `SMOKEPROOF_KEEP_STDERR=1` | 標準エラー出力に手を加えない．指定しないと，macOSでは，システムがどのプログラムにも書く行（入力メソッドの1行，注釈を初めて選んだときのOpenGLの3行）を取り除く（`docs/tools/mupdf-gl.md`を参照） |
| `SMOKEPROOF_SETTINGS=`*ファイル* | 表示の設定（`s`キー）を，ホームディレクトリの`.smokeproof.settings`でなく，このファイルに保存する |
| `SMOKEPROOF_PANEL_ROOM=`*n* | 試験用．ウィンドウの下に*n*ピクセル，上には余地がないものとして扱い，パネルをスクロールさせる |
| `SMOKEPROOF_NO_TRACKPAD=1` | macOS：トラックパッドのスクロールを，0.3.8より前と同じくGLUTに任せる（その場合は効かない） |
| `SMOKEPROOF_SCROLL_DEBUG=1` | macOS：トラックパッドのスクロールで届いた量を標準エラー出力に書く |
| `SMOKEPROOF_HIDPI_DEBUG=1` | ディスプレイについて調べた結果を標準エラー出力に書く |
| `SMOKEPROOF_LANG_DEBUG=1` | UIの文言のうち日本語訳がまだないものを，表示されたときに標準エラー出力に書く（`untranslated: ...`） |
| `SMOKEPROOF_TIME_DEBUG=1` | 文書を開く・読み込み直す・描くそれぞれの段階にかかった時間と，各フレームを何で描いたかを標準エラー出力に書く |
| `SMOKEPROOF_COMPARE=1` | オプション`-O`と同じ：新旧の比較のパネルを最初から出す |
| `SMOKEPROOF_SPAWN_DEPTH` | ビューアー自身が設定する（macOS）：ビューアーがビューアーを起動した回数の連なり（2つ目の書類は別のビューアーが開く）．16を超えると，それ以上は起動しない．誤りがあってもビューアーが際限なく増えないための歯止め |
| `SMOKEPROOF_HISTORY` | 最後に読んでいた位置を保存するファイル．指定しなければホームディレクトリ（`$XDG_CACHE_HOME`があればその中）の`.smokeproof.history`．このファイルがまだないあいだは，0.3.10まで使っていたMuPDFのビューアーの履歴`.mupdf.history`を読んで始める（そちらには書き込まない） |
| `BROWSER` | 文書の外へ出るリンクを開くプログラム |

### おおもとの版

ファイルが書き換えられたあとでも最初に開いた版を表示できるように，ビューアーは開いたときの
ファイルの写しを取っておく．場所は`~/.cache/smokeproof`（`XDG_CACHE_HOME`があれば
`$XDG_CACHE_HOME/smokeproof`）の`opened-first-`*プロセスID*で，アクセラレータのファイルと
同じディレクトリである．macOSのファイルシステムAPFSでは，写しはクローンになる．元のファイルが
書き換えられるまではディスクを使わず，書き換えられたあとは古いファイル1つ分を使う．
ほかのファイルシステムやほかのプラットフォームでは，開いたときに普通のコピーを作る．
写しはビューアーの終了時に消える．異常終了などで残った写しは，次に起動したビューアーが消す．
おおもとの版は，読み込み直してファイルが変わっていたときにだけ写しから開くので，見比べない使い方では
ほかに負担はない．

## アプリケーション（macOS）

ビューアーはアプリケーション`SmokeProof.app`でもある．同じプログラムに，アイコンとメニューバーが
付く．書類を見るのも新旧を比べるのも同じひとつのアプリケーションで，起動のときに選ぶものはない．

- **開く．** Finderの「このアプリケーションで開く」，アイコンへのドロップ，
  `open -a SmokeProof 文書.pdf`，メニューの「ファイル」→「開く…」（Command+O）と
  「最近使った書類」で開く．書類なしで起動すると，開く書類を尋ねる．PDFの既定のアプリケーションには
  ならない．
- **書類ひとつにビューアーひとつ．** 書類は，それぞれ別のビューアー（別のプロセス）が表示する．
  2つ目の書類を開くと別のビューアーが起動するので，Dockには書類の数だけアイコンが並ぶ．
- **メニューバー．** 「ファイル」に，開く…，最近使った書類，再読み込み（Command+R），
  文書の情報（Command+I），閉じる（Command+W）．「表示」に，各パネルとページの合わせ方
  （名前の中にキーを示してある）．「ヘルプ」に，キー操作の一覧（F1）．どの項目も，そのキーと
  同じ動きをする．「設定…」（Command+,）は`s`キーのパネルである．終了（Command+Q）と
  「閉じる」は，`q`と同じように終了する．
- **最近使った書類**は，macOSがアプリケーションごとに持っている一覧である．Dockのアイコンの
  メニューにも出る．履歴を別のファイルに取っているビューアー（`SMOKEPROOF_HISTORY`）は，
  この一覧に何も足さない．
- **コマンドも同じプログラム．** `smokeproof`と`smokeproof-gl`は上のオプションを取る．
  アプリケーションは，設定ファイルの設定に従う．

Homebrewはアプリケーションをビルドして，`$(brew --prefix smokeproof)/SmokeProof.app`に置く．
「アプリケーション」フォルダーに並べるには，次のようにする．

```sh
ln -sfn "$(brew --prefix smokeproof)/SmokeProof.app" /Applications/SmokeProof.app
```

ダウンロードしたものではなく手許でビルドしたものなので，開発者の証明書による署名はなく，
要りもしない．

## バージョン

SmokeProofは，基にしているMuPDFのバージョンとは別に，独自のバージョン番号を持つ．
ツールは両方を表示する．

```text
$ sptool -v
sptool version 0.5.2 (a fork of mutool from MuPDF 1.29.0)
```

SmokeProofのバージョンは[`include/mupdf/smokeproof.h`](include/mupdf/smokeproof.h)で定義している．
`include/mupdf/fitz/version.h`の`FZ_VERSION`は，SmokeProofが基にしているMuPDFのリリースの
バージョンのままである．

## Homebrewでのインストール

```sh
brew tap yuw/smokeproof
brew trust yuw/smokeproof
brew install yuw/smokeproof/smokeproof
```

アップデートは次のとおりである．

```sh
brew update
brew upgrade smokeproof
```

ビューアーは，アプリケーション`SmokeProof.app`としてもインストールされる（上の
「アプリケーション」を参照）．

SmokeProofは，Homebrewの`mupdf`と並べてインストールできる．両者に同じ名前のコマンドはない．
ライブラリとヘッダーはHomebrewのprefixへリンクしない．`$(brew --prefix smokeproof)/libexec`に
ある．

タップは<https://github.com/yuw/homebrew-smokeproof>にある．

## ソースからのビルド

サードパーティのライブラリはgitのサブモジュールである．`.gitmodules`のURLはMuPDFと同じく
相対指定なので，このフォークでは，取得するときにArtifexSoftwareのリポジトリへ読み替える
必要がある．

```sh
git clone https://github.com/yuw/smokeproof.git
cd smokeproof
git -c url.https://github.com/ArtifexSoftware/.insteadOf=https://github.com/yuw/ submodule update --init --depth 1
```

続いて，macOSでは次のようにビルドする．

```sh
make build=release USE_SYSTEM_GLUT=yes apps
```

これで`build/release/sptool`と`build/release/smokeproof-gl`，それにビューアーの短い名前の
リンク`build/release/smokeproof`ができる．
`make build=release USE_SYSTEM_GLUT=yes prefix=/some/where install-apps`で
この3つをインストールでき，`make man`でmanページ（`sptool.1`，`sptool-draw.1`，
`smokeproof.1`など）が`build/man`にできる（pandocが要る）．
ライブラリとヘッダーはMuPDFのインターフェースなので，名前はMuPDFのまま
（`libmupdf`，`include/mupdf`）である．

`make build=release USE_SYSTEM_GLUT=yes app`で，アプリケーション
`build/release/SmokeProof.app`（上の「アプリケーション」を参照）ができる．材料はビューアーと
`platform/gl/SmokeProof.app.plist`，アイコン`platform/gl/SmokeProof.icns`である．
`make ... appdir=/some/where install-app`でコピーする．アイコンの絵は
`platform/gl/smokeproof-icon.svg`にあり，`make app-icon`で，`sptool`と`sips`と`iconutil`を
使って`.icns`を作り直せる．

Windowsでは，Visual Studioのソリューション`platform/win32/mupdf.sln`で
`sptool.exe`と`smokeproof-gl.exe`ができる．プロジェクトの名前は`mutool`と`mupdf-gl`の
ままである．ただしWindowsでのビルドは試していない（SmokeProofの開発と試験はmacOSで
行っている）．

ほかのプラットフォームやビルドのオプションは，MuPDFのビルド手順を参照すること．
<https://mupdf.readthedocs.io/en/latest/guide/install.html>

## 説明書

SmokeProof独自の説明書はまだない．MuPDFの説明書がそのまま当てはまる．
<https://mupdf.readthedocs.io/en/latest/>

## ライセンス

SmokeProofは，MuPDFと同じく，GNU Affero General Public Licenseのバージョン3，または
（利用者の選択により）それ以降のバージョンのもとで配布する．全文は[`COPYING`](COPYING)に
ある．

MuPDF is Copyright (c) 2006-2026 Artifex Software, Inc.

このプログラムは有用であることを願って配布するが，**いかなる保証もない**．商品性や
特定の目的への適合性についての黙示の保証もない．詳しくはGNU Affero General Public
Licenseを参照すること．この節は要約であり，法的に効力を持つのは`COPYING`である．

ArtifexはMuPDFを商用ライセンスでも提供している．それはSmokeProofには及ばない．

## 不具合の報告

SmokeProofの不具合は<https://github.com/yuw/smokeproof>へ報告する．特定のファイルで起きる
問題のときは，そのファイルを添付する．

SmokeProofの不具合を，MuPDFの開発者へ報告しないこと．同じ問題がMuPDFそのものでも起きる
ときは，[`README.MuPDF`](README.MuPDF)にある方法でMuPDFへ報告できる．
