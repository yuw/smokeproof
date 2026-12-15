# BiPDF

BiPDFは，PDFビューアーとコマンドラインツールの一式である．
[MuPDF](https://mupdf.com/)のフォークである．

An English version is in [README.md](README.md).

BiPDFは，MuPDFの開発元であるArtifex Software, Inc.と提携しておらず，同社の承認を
受けたものでもない．MuPDF自身のREADMEは，このリポジトリに[`README.MuPDF`](README.MuPDF)として
元のまま残してある．

## MuPDFとの違い

BiPDFはMuPDFにほぼそのまま追従している．いまのところ，違いは次の点である．
改変の完全な一覧は，日付と対象のファイルとともに[`CHANGES.BiPDF`](CHANGES.BiPDF)に
ある．

- **FreeType 2.15.0で文字が巨大に描かれない．** FreeType 2.15.0は，一部の変換行列
  （たとえば45°の回転に反転を合わせたもの）を誤って退化した行列とみなし，単位行列に
  置き換える．このFreeTypeにリンクしたMuPDFは，該当する文字を変換しないまま，つまり
  巨大で回転もしない形で描く．BiPDFはグリフの輪郭を自前で変換するので，この判定の
  影響を受けない．
- **独自の名前とバージョン番号を持つ．** 後述する．
- **書き出すファイルがBiPDFを名乗る．** BiPDFが書き出したPDFの`Producer`は
  `BiPDF 0.1.2 (a fork of MuPDF 1.29.0)`になる．MuPDFが書いたファイルと取り違えない
  ためである．

## コマンド

| コマンド | 説明 |
|---|---|
| `bipdf` | ビューアー（`bipdf-gl`と同じプログラム） |
| `bipdf-gl` | ビューアー（MuPDFの`mupdf-gl`） |
| `bitool` | コマンドラインツール（MuPDFの`mutool`） |

使い方は，対応するMuPDFのコマンドと同じである．

```sh
bipdf document.pdf
bitool draw -r 300 -o page-%d.png document.pdf
```

manページも同じ名前で引ける（`man bipdf`，`man bitool`，`man bitool-draw`）．
使い方の表示とmanページの大半は，いまも`mutool`や`mupdf-gl`と書いている．
そこは`bitool`や`bipdf-gl`と読み替える．

## バージョン

BiPDFは，基にしているMuPDFのバージョンとは別に，独自のバージョン番号を持つ．
ツールは両方を表示する．

```text
$ bitool -v
bitool version 0.1.2 (a fork of mutool from MuPDF 1.29.0)
```

BiPDFのバージョンは[`include/mupdf/bipdf.h`](include/mupdf/bipdf.h)で定義している．
`include/mupdf/fitz/version.h`の`FZ_VERSION`は，BiPDFが基にしているMuPDFのリリースの
バージョンのままである．

## Homebrewでのインストール

```sh
brew tap yuw/bipdf
brew trust yuw/bipdf
brew install yuw/bipdf/bipdf
```

アップデートは次のとおりである．

```sh
brew update
brew upgrade bipdf
```

BiPDFは，Homebrewの`mupdf`と並べてインストールできる．両者に同じ名前のコマンドはない．
ライブラリとヘッダーはHomebrewのprefixへリンクしない．`$(brew --prefix bipdf)/libexec`に
ある．

タップは<https://github.com/yuw/homebrew-bipdf>にある．

## ソースからのビルド

サードパーティのライブラリはgitのサブモジュールである．`.gitmodules`のURLはMuPDFと同じく
相対指定なので，このフォークでは，取得するときにArtifexSoftwareのリポジトリへ読み替える
必要がある．

```sh
git clone https://github.com/yuw/bipdf.git
cd bipdf
git -c url.https://github.com/ArtifexSoftware/.insteadOf=https://github.com/yuw/ submodule update --init --depth 1
```

続いて，macOSでは次のようにビルドする．

```sh
make build=release USE_SYSTEM_GLUT=yes apps
```

これで`build/release/mutool`と`build/release/mupdf-gl`ができる．ソースからのビルドでは
ファイル名はMuPDFのままで，`bitool`と`bipdf-gl`の名前でインストールするのは
Homebrewのパッケージだけである．

ほかのプラットフォームやビルドのオプションは，MuPDFのビルド手順を参照すること．
<https://mupdf.readthedocs.io/en/latest/guide/install.html>

## 説明書

BiPDF独自の説明書はまだない．MuPDFの説明書がそのまま当てはまる．
<https://mupdf.readthedocs.io/en/latest/>

## ライセンス

BiPDFは，MuPDFと同じく，GNU Affero General Public Licenseのバージョン3，または
（利用者の選択により）それ以降のバージョンのもとで配布する．全文は[`COPYING`](COPYING)に
ある．

MuPDF is Copyright (c) 2006-2026 Artifex Software, Inc.

このプログラムは有用であることを願って配布するが，**いかなる保証もない**．商品性や
特定の目的への適合性についての黙示の保証もない．詳しくはGNU Affero General Public
Licenseを参照すること．この節は要約であり，法的に効力を持つのは`COPYING`である．

ArtifexはMuPDFを商用ライセンスでも提供している．それはBiPDFには及ばない．

## 不具合の報告

BiPDFの不具合は<https://github.com/yuw/bipdf>へ報告する．特定のファイルで起きる
問題のときは，そのファイルを添付する．

BiPDFの不具合を，MuPDFの開発者へ報告しないこと．同じ問題がMuPDFそのものでも起きる
ときは，[`README.MuPDF`](README.MuPDF)にある方法でMuPDFへ報告できる．
