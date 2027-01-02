// Copyright (C) 2026 yuw
//
// This file is part of SmokeProof, a modified version of MuPDF.
//
// SmokeProof is free software: you can redistribute it and/or modify it under the
// terms of the GNU Affero General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version.
//
// SmokeProof is distributed in the hope that it will be useful, but WITHOUT ANY
// WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
// details.
//
// You should have received a copy of the GNU Affero General Public License
// along with SmokeProof. If not, see <https://www.gnu.org/licenses/agpl-3.0.en.html>

/*
	The language of the viewer's interface: Japanese where the user's
	environment is Japanese, English everywhere else, unless the -L option
	chose one.

	The text in the source is English. The widgets look their labels up
	here (see ui_tr) and draw the Japanese text when there is one, so the
	code that calls them does not have to change. Names that belong to
	PDF itself -- annotation types, icons, line endings, box names, color
	spaces -- are not translated.

	A translation of a format string takes the same arguments in the same
	order as the English.
*/

#include "gl-app.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "mupdf/smokeproof-inspect.h"

struct pair { const char *en, *ja; };

static struct pair table[] = {
	/* Buttons used all over */
	{ "Okay", "OK" },
	{ "Cancel", "キャンセル" },
	{ "Quit", "終了" },
	{ "Discard", "破棄" },
	{ "Reload", "再読み込み" },
	{ "Save", "保存" },
	{ "Open", "開く" },
	{ "Replace", "置き換える" },
	{ "Close", "閉じる" },
	{ "Delete", "削除" },
	{ "Clear", "消去" },
	{ "Done", "完了" },
	{ "Edit", "編集" },
	{ "Sign", "署名" },
	{ "Undo", "取り消す" },
	{ "Redo", "やり直す" },
	{ "None", "なし" },
	{ "%s: %d", "%s：%d" },
	{ "%s: ", "%s：" },

	/* The main window */
	{ "Do you want to open this external link?", "この外部リンクを開きますか？" },
	{ "SmokeProof %s (a fork of MuPDF %s)", "SmokeProof %s（MuPDF %sのフォーク）" },
	{ "%C The document has unsaved changes. Are you sure you want to quit?",
		"%C 文書に保存していない変更があります．終了しますか？" },
	{ "%C The document has unsaved changes. Are you sure you want to reload?",
		"%C 文書に保存していない変更があります．読み込み直しますか？" },
	{ "Password:", "パスワード：" },
	{ "Undo history:", "取り消しの履歴：" },
	{ "Original Document", "元の文書" },
	{ "Config...", "構成…" },
	{ "Layers:", "レイヤー：" },
	{ "Searching page %d...", "%dページを検索中…" },
	{ "Searching chapter %d page %d...", "第%d章の%dページを検索中…" },
	{ "Search:", "検索：" },
	{ "Not found: %s", "見つかりません：%s" },
	{ "Written again (key r reads it) - ", "更新あり（rで読み込み直す） - " },
	{ "Ignore case", "大文字と小文字を区別しない" },
	{ "Ignore diacritics", "ダイアクリティカルマークを区別しない" },
	{ "Regexp", "正規表現" },
	{ "Select a document to open:", "開く文書を選んでください：" },

	/* Document information */
	{ "File: %s\n\n", "ファイル：%s\n\n" },
	{ "Title: %s\n", "タイトル：%s\n" },
	{ "Author: %s\n", "作成者：%s\n" },
	{ "Format: %s\n", "形式：%s\n" },
	{ "Encryption: %s\n", "暗号化：%s\n" },
	{ "PDF Creator: %s\n", "PDFの作成元：%s\n" },
	{ "PDF Producer: %s\n", "PDFの変換元：%s\n" },
	{ "Subject: %s\n", "サブタイトル：%s\n" },
	{ "Keywords: %s\n", "キーワード：%s\n" },
	{ "Creation date: %s\n", "作成日：%s\n" },
	{ "Modification date: %s\n", "更新日：%s\n" },
	{ "Permissions: %s\n", "許可：%s\n" },
	{ "print, ", "印刷，" },
	{ "copy, ", "コピー，" },
	{ "edit, ", "編集，" },
	{ "annotate, ", "注釈，" },
	{ "form, ", "フォーム，" },
	{ "accessibility, ", "アクセシビリティ，" },
	{ "assemble, ", "ページの組み替え，" },
	{ "print-hq, ", "高品質の印刷，" },
	{ "none", "なし" },
	{ ", ", "，" },
	{ "doc, ", "文書，" },
	{ "user, ", "ユーザー，" },
	{ "PDF %sdocument with %d update%s\n", "PDF文書%s（更新%d回）%s\n" },
	{ "linearized ", "（リニアライズ済み）" },
	{ "Change history seems valid.\n", "変更の履歴は正しいようです．\n" },
	{ "Invalid changes made to the document in the last update.\n", "最後の更新で，文書に不正な変更が加えられています．\n" },
	{ "Invalid changes made to the document in the penultimate update.\n", "最後から2番目の更新で，文書に不正な変更が加えられています．\n" },
	{ "Invalid changes made to the document %d updates ago.\n", "%d回前の更新で，文書に不正な変更が加えられています．\n" },
	{ "Signature %d: CERT: %s, DIGEST: %s%s\n", "署名%d：証明書：%s，ダイジェスト：%s%s\n" },
	{ ", Changed since", "，署名後に変更あり" },
	{ "Signature %d: Unsigned\n", "署名%d：未署名\n" },
	{ "Signature %d: Error\n", "署名%d：エラー\n" },
	{ "No updates since document creation\n", "文書の作成後に更新はありません\n" },
	{ "Document changes conform to permissions\n", "文書の変更は許可の範囲内です\n" },
	{ "Document permissions violated %d updates ago\n", "%d回前の更新で，文書の許可に反する変更があります\n" },
	{ "Page: %d / %d\n", "ページ：%d / %d\n" },
	{ "Page Label: %s\n", "ページ番号の表記：%s\n" },
	{ "Size: %d x %d (%s - %s)\n", "大きさ：%d x %d（%s，%s）\n" },
	{ "Size: %d x %d (%s)\n", "大きさ：%d x %d（%s）\n" },
	{ "Page boxes shown: all", "表示中のページボックス：すべて" },
	{ "Page boxes shown: %s", "表示中のページボックス：%s" },
	{ "Not set", "設定なし" },
	{ "Close panel (Esc)", "パネルを閉じる（Esc）" },
	{ "Settings of the interface", "表示の設定" },
	{ "Colors:", "配色：" },
	{ "Dark", "ダーク" },
	{ "Light", "ライト" },
	{ "Size of the text:", "文字の大きさ：" },
	{ "Font for Latin text:", "欧文の書体：" },
	{ "Font for Japanese text:", "和文の書体：" },
	{ "(the default)", "（既定）" },
	{ "Back to the defaults", "既定に戻す" },
	{ "This font cannot be used.", "この書体は使えません．" },
	{ " - actual size (%g ppi)", " - 原寸（%g ppi）" },
	{ " - spread: %d", " - 見開き：%d" },
	{ " - spread: %d | %d", " - 見開き：%d | %d" },
	{ "Comparing versions", "新旧の比較" },
	{ "NEW", "新" },
	{ "OLD", "旧" },
	{ "the present version", "今の版" },
	{ "the version opened first", "最初に開いた版" },
	{ "none yet", "まだありません" },
	{ "has no such page", "このページはありません" },
	{ "Tab: the other version", "Tab：新旧を切り替える" },
	{ "Esc: the new version", "Esc：新に戻る" },
	{ "r: reload the file;", "r：読み込み直すと，" },
	{ "the version opened now", "いま開いている版が" },
	{ "stays as the old one", "旧として残ります" },
	{ "OLD stays the same", "旧は終了するまで" },
	{ "until the viewer quits", "入れ替わりません" },
	{ "O: close this panel", "O：このパネルを閉じる" },
	{ "Boxes of characters and figures", "文字と図版の枠" },
	{ "Shown: the page and the boxes", "表示：ページと枠" },
	{ "Shown: the boxes only", "表示：枠だけ" },
	{ "Body", "ボディー" },
	{ "Ink bounds", "インク境界" },
	{ "Images", "画像" },
	{ "Paths", "図形（パス）" },
	{ "not shown", "表示しない" },
	{ "  Latin, em by OS/2: %d fonts", "  欧文（OS/2の値で配置）：%d書体" },
	{ "  Latin, em by Ascent: %d fonts", "  欧文（Ascentの比で配置）：%d書体" },
	{ "%s: %s", "%s：%s" },
	{ "X: page, page and boxes, boxes", "X：ページ→ページと枠→枠だけ" },
	{ "K: body, ink bounds, both", "K：ボディー→インク境界→両方" },
	{ "V: the boxes of the paths", "V：図形（パス）の枠" },
	{ "Esc: close this panel", "Esc：このパネルを閉じる" },

	/* The menu bar of the application (macOS). */
	{ "File", "ファイル" },
	{ "Open...", "開く…" },
	{ "Open Recent", "最近使った書類" },
	{ "Document Information", "文書の情報" },
	{ "View", "表示" },
	{ "Compare Versions (O)", "新旧の比較（O）" },
	{ "Other Version (Tab)", "新旧を切り替える（Tab）" },
	{ "Page Boxes (B)", "ページボックス（B）" },
	{ "Boxes of Characters and Figures (X)", "文字と図版の枠（X）" },
	{ "Annotations (a)", "注釈（a）" },
	{ "Inspect (D)", "解析（D）" },
	{ "Outline (o)", "目次（o）" },
	{ "Interface Settings (s)", "表示の設定（s）" },
	{ "Actual Size (P)", "原寸で表示（P）" },
	{ "Fit Width (W)", "幅に合わせる（W）" },
	{ "Fit Height (H)", "高さに合わせる（H）" },
	{ "Fit Page (Z)", "ページ全体を表示（Z）" },
	{ "Fit Window to Page (w)", "ウィンドウをページに合わせる（w）" },
	{ "Full Screen (f)", "全画面表示（f）" },
	{ "Window Only (Esc)", "ウィンドウだけに戻す（Esc）" },
	{ "Help", "ヘルプ" },
	{ "Keys (F1)", "キー操作の一覧（F1）" },
	{ "ICC rendering: %s.\n", "ICCによる色の変換：%s\n" },
	{ "Spot rendering: %s.\n", "特色の描画：%s\n" },
	{ "on", "オン" },
	{ "off", "オフ" },
	{ "Em size: %g\n", "emの大きさ：%g\n" },
	{ "CSS: %s\n", "CSS：%s\n" },

	/* The inspection panel */
	{ "Inspect page %d", "%dページの解析" },
	{ "#%d of %d\n", "#%d（全%d件）\n" },
	{ "Elements at a point", "クリックした位置の要素" },
	{ "Print checks", "印刷用チェック" },
	{ "Fonts of the page", "ページのフォント" },
	{ "Structure of the document", "文書の構造" },
	{ "Search the document", "文書の検索" },
	{ "This page cannot be inspected.", "このページは解析できません．" },
	{ "Click the page to see what is drawn there.", "ページをクリックすると，その位置に描かれているものを表示します．" },
	{ "Nothing is drawn at this point.", "この位置には何も描かれていません．" },
	{ "This object cannot be shown.", "このオブジェクトは表示できません．" },
	{ "Choose a match: one in an object shows the object, one in a page goes to the page.",
		"見つかった箇所を選んでください．オブジェクトの中ならそのオブジェクトを表示し，ページの中ならそのページへ移ります．" },
	{ "Type text and press Return to search the objects and the content streams.",
		"文字列を入力してReturnを押すと，オブジェクトとコンテンツストリームを検索します．" },
	{ "Open the tree with the triangles; choose an entry to see its object.",
		"三角でツリーを開きます．項目を選ぶと，そのオブジェクトを表示します．" },
	{ "1 element at %g, %g pt:", "1件の要素（%g, %g pt）：" },
	{ "%d elements at %g, %g pt:", "%d件の要素（%g, %g pt）：" },
	{ "Elements at the point clicked:", "クリックした位置の要素：" },
	{ "Glyphs (choose one to see its outline):", "グリフ（選ぶと輪郭を表示）：" },
	{ "  MISSING (.notdef)", "  欠損（.notdef）" },
	{ "glyph %d, CID %d, U+%04X %s", "グリフ%d，CID %d，U+%04X %s" },
	{ "glyph %d, CID %d, no Unicode value", "グリフ%d，CID %d，Unicodeの値なし" },
	{ "Back to the details", "詳細に戻る" },
	{ "ink bounds %.0f %.0f %.0f %.0f", "インク境界 %.0f %.0f %.0f %.0f" },
	{ "advance %.0f (1000 to the em)", "送り幅 %.0f（1emを1000とする）" },
	{ "This glyph has no outline.", "このグリフには輪郭がありません．" },
	{ "Matches:", "見つかった箇所：" },
	{ "1 match:", "1件：" },
	{ "%d matches:", "%d件：" },
	{ "%d matches; the first %d:", "%d件（先頭の%d件を表示）：" },
	{ "object %d: %s", "オブジェクト%d：%s" },
	{ "page %d, line %d: %s", "%dページ，%d行：%s" },
	{ "form %d, line %d: %s", "フォーム%d，%d行：%s" },
	{ "object %d\n", "オブジェクト%d\n" },
	{ "\nstream: %d bytes when decoded, binary\n", "\nストリーム：展開後%dバイト，バイナリ\n" },
	{ "\nstream: %d bytes when decoded; from line %d:\n", "\nストリーム：展開後%dバイト．%d行から：\n" },
	{ "\nstream: %d bytes when decoded; the beginning:\n", "\nストリーム：展開後%dバイト．先頭の部分：\n" },
	{ "\nstream: %d bytes when decoded:\n", "\nストリーム：展開後%dバイト：\n" },

	/* Saving */
	{ "PDF write options:", "PDFの書き出しの設定：" },
	{ "Snapshot", "スナップショット" },
	{ "High Security", "高セキュリティ" },
	{ "WARNING: High Security saving is a lossy procedure! Keep your original file safe.",
		"警告：高セキュリティでの保存は元に戻せない変換です．元のファイルを残しておいてください．" },
	{ "Resolution:", "解像度：" },
	{ "OCR Language:", "OCRの言語：" },
	{ "Incremental", "増分保存" },
	{ "WARNING: Saving non-incrementally will break existing signatures",
		"警告：増分保存にしないと，既存の署名が無効になります" },
	{ "WARNING: Saving will break existing signatures", "警告：保存すると，既存の署名が無効になります" },
	{ "Pretty-print", "読みやすく整形" },
	{ "Ascii", "ASCIIで書く" },
	{ "Decompress", "展開する" },
	{ "Compress", "圧縮する" },
	{ "Compress images", "画像を圧縮する" },
	{ "Compress fonts", "フォントを圧縮する" },
	{ "Object streams", "オブジェクトストリーム" },
	{ "Preserve metadata", "メタデータを保つ" },
	{ "Linearize", "リニアライズ" },
	{ "Garbage collect", "不要なオブジェクトを除く" },
	{ "Clean syntax", "構文を整える" },
	{ "Sanitize syntax", "構文を検査して直す" },
	{ "Encryption:", "暗号化：" },
	{ "Keep", "そのまま" },
	{ "RC4, 40 bit", "RC4，40ビット" },
	{ "RC4, 128 bit", "RC4，128ビット" },
	{ "AES, 128 bit", "AES，128ビット" },
	{ "AES, 256 bit", "AES，256ビット" },
	{ "User password:", "ユーザーパスワード：" },
	{ "Owner password:", "オーナーパスワード：" },
	{ "%s failed: %s", "%sに失敗しました：%s" },
	{ "Initializing.", "準備しています．" },
	{ "Finalizing.", "仕上げています．" },
	{ "%s: %d / %d", "%s：%d / %d" },
	{ "Page", "ページ" },
	{ "High Security Save", "高セキュリティでの保存" },
	{ "Redacting all pages in document.", "文書の全ページを墨消ししています．" },
	{ "Marking all search results for redaction.", "検索結果のすべてに墨消しの印を付けています．" },
	{ "Select where to save the snapshot:", "スナップショットの保存先を選んでください：" },
	{ "Select where to save the redacted document:", "墨消しした文書の保存先を選んでください：" },
	{ "Select where to save the signed document:", "署名した文書の保存先を選んでください：" },
	{ "Select where to save the document:", "文書の保存先を選んでください：" },
	{ "Save attachment as:", "添付ファイルの保存先：" },
	{ "Select file to attach:", "添付するファイルを選んでください：" },
	{ "Select file for customized stamp:", "スタンプに使うファイルを選んでください：" },
	{ "Do you want to replace it?", "置き換えますか？" },
	{ "%C File %s already exists!", "%C ファイル%sはすでにあります．" },

	/* The annotation editor */
	{ "Author: %s", "作成者：%s" },
	{ "Date: %s", "日付：%s" },
	{ "Flags: %s", "フラグ：%s" },
	{ "Flags:", "フラグ：" },
	{ "Contents:", "内容：" },
	{ "Create...", "作成…" },
	{ "Popup: %d 0 R", "ポップアップ：%d 0 R" },
	{ "Caption", "キャプション" },
	{ "QuadPoints: %d", "QuadPoints：%d" },
	{ "Vertices: %d", "頂点：%d" },
	{ "InkList: %d strokes", "InkList：%d本の線" },
	{ "Image...", "画像…" },
	{ "Save...", "保存…" },
	{ "Embed...", "埋め込む…" },
	{ "Save PDF...", "PDFを保存…" },
	{ "Intent", "用途" },
	{ "Border", "枠線" },
	{ "Style", "線種" },
	{ "Effect", "効果" },
	{ "Callout", "引き出し線の端" },
	{ "Language", "言語" },
	{ "Text Align", "行そろえ" },
	{ "Text Font", "フォント" },
	{ "Text Size", "文字サイズ" },
	{ "Text Color", "文字の色" },
	{ "Line End 1", "線の始点" },
	{ "Line End 2", "線の終点" },
	{ "Leader", "補助線" },
	{ "Icon", "アイコン" },
	{ "Color", "色" },
	{ "InteriorColor", "内側の色" },
	{ "Opacity", "不透明度" },
	{ "Left", "左" },
	{ "Center", "中央" },
	{ "Right", "右" },
	{ "Solid", "実線" },
	{ "Dashed", "破線" },
	{ "Dotted", "点線" },
	{ "Small clouds", "小さい雲形" },
	{ "Large clouds", "大きい雲形" },
	{ "Enormous clouds", "特大の雲形" },
	{ "Aqua", "水色" },
	{ "Black", "黒" },
	{ "Blue", "青" },
	{ "Fuchsia", "赤紫" },
	{ "Gray", "灰色" },
	{ "Green", "緑" },
	{ "Lime", "黄緑" },
	{ "Maroon", "栗色" },
	{ "Navy", "紺" },
	{ "Olive", "オリーブ" },
	{ "Orange", "オレンジ" },
	{ "Purple", "紫" },
	{ "Red", "赤" },
	{ "Silver", "銀色" },
	{ "Teal", "青緑" },
	{ "White", "白" },
	{ "Yellow", "黄" },

	/* The redaction editor */
	{ "Add Redaction", "墨消しを追加" },
	{ "Mark search in page", "ページ内の検索結果に印を付ける" },
	{ "Mark search in document", "文書内の検索結果に印を付ける" },
	{ "When Redacting:", "墨消しするとき：" },
	{ "Draw black boxes", "黒い四角を描く" },
	{ "Keep images", "画像を残す" },
	{ "Remove images", "画像を取り除く" },
	{ "Erase pixels", "画素を消す" },
	{ "Keep line art", "線画を残す" },
	{ "Remove covered line art", "覆われた線画を取り除く" },
	{ "Remove touched line art", "かかった線画を取り除く" },
	{ "Remove text", "文字を取り除く" },
	{ "Keep text", "文字を残す" },
	{ "Remove invisible text", "見えない文字を取り除く" },
	{ "Redact Page", "ページを墨消し" },
	{ "Redact Document", "文書を墨消し" },

	/* Forms and signatures */
	{ "Signed document successfully.", "文書に署名しました．" },
	{ "Signature cleared successfully.", "署名を消去しました．" },
	{ "Select an image for use in signature:", "署名に使う画像を選んでください：" },
	{ "Preview:", "プレビュー：" },
	{ "Graphic:", "図：" },
	{ "Name", "名前" },
	{ "Image", "画像" },
	{ "Select image", "画像を選ぶ" },
	{ "Text:", "文字：" },
	{ "Labels", "見出し" },
	{ "Common name", "一般名" },
	{ "Distinguished name", "識別名" },
	{ "Date", "日付" },
	{ "Logo", "ロゴ" },
	{ "Reason:", "理由：" },
	{ "Location:", "場所：" },
	{ "Select a certificate file to sign with:", "署名に使う証明書のファイルを選んでください：" },
	{ "Would you like to sign this field?", "このフィールドに署名しますか？" },
	{ "Signature field is read-only.", "この署名フィールドは読み取り専用です．" },
	{ "Distinguished name: %s.", "識別名：%s" },
	{ "Certificate error: %s", "証明書のエラー：%s" },
	{ "Certificate is trusted.", "証明書は信頼されています．" },
	{ "Digest error: %s", "ダイジェストのエラー：%s" },
	{ "The signature is valid, but there have been edits since signing.",
		"署名は有効ですが，署名のあとに編集されています．" },
	{ "The signature is valid, and there have been no edits since signing.",
		"署名は有効で，署名のあとに編集されていません．" },
	{ "The fields signed by this signature have unsaved changes that will invalidate the signature.",
		"この署名の対象のフィールドに，署名を無効にする未保存の変更があります．" },
	{ "The fields signed by this signature are unchanged.",
		"この署名の対象のフィールドは変更されていません．" },
	{ "This signature was invalidated in the last update by the signed fields being changed.",
		"この署名は，最後の更新で対象のフィールドが変更されたため無効になりました．" },
	{ "This signature was invalidated in the penultimate update by the signed fields being changed.",
		"この署名は，最後から2番目の更新で対象のフィールドが変更されたため無効になりました．" },
	{ "This signature was invalidated %d updates ago by the signed fields being changed.",
		"この署名は，%d回前の更新で対象のフィールドが変更されたため無効になりました．" },

	/* The key bindings shown by F1 */
	{
		"The middle mouse button (scroll wheel button) pans the document view. "
		"The right mouse button selects text and copies it to the clipboard: with Control by words, with Control and Shift by lines, with Shift as a rectangle. "
		"The wheel scrolls, and zooms with Control. "
		"A number typed before a key is its argument."
		"\n"
		"\n"
		"F1 - show this message\n"
		"` F12 - show javascript console\n"
		"i - show document information\n"
		"o - show document outline\n"
		"u - show undo history\n"
		"Y - show layer list\n"
		"a - show annotation editor\n"
		"D - inspect what the page draws, its fonts, print checks and the structure of the document\n"
		"s - settings of the interface: dark or light, the fonts and the size of the text\n"
		"R - show redaction editor\n"
		"x - show mouse coordinates\n"
		"L - highlight links\n"
		"F - highlight form fields\n"
		"r - reload file\n"
		"Tab - after a reload of a file that has changed: the version opened first and the present one in turn\n"
		"O - show or hide the panel of the two versions\n"
		"S - save file (only for PDF)\n"
		"q - quit\n"
		"\n"
		"< - decrease E-book font size\n"
		"> - increase E-book font size\n"
		"[number] < or > - set E-book font size\n"
		"B - outline the page boxes: all, then TrimBox, CropBox, BleedBox, ArtBox, MediaBox\n"
		"X - the boxes of the characters and figures: the page and the boxes, the boxes only, none\n"
		"K - while they are shown: the body of the characters, their ink bounds, both\n"
		"V - while they are shown: show or hide the boxes of the paths\n"
		"P - show the page at its actual size, as large as on paper\n"
		"d - two pages side by side, as in the open book; a click on the other page makes it the page that the rest works on\n"
		"M - while they are: the odd pages on the right (a book bound on the left), or on the left\n"
		"A - toggle anti-aliasing\n"
		"[number] A - set the anti-aliasing level\n"
		"I - toggle inverted color mode\n"
		"C - toggle tinted color mode\n"
		"E - toggle ICC color management\n"
		"e - toggle spot color emulation\n"
		"c - toggle document/user css\n"
		"\n"
		"f - fullscreen window\n"
		"w - shrink wrap window\n"
		"W - fit to width\n"
		"H - fit to height\n"
		"Z - fit to page\n"
		"z - reset zoom\n"
		"[number] z - set zoom resolution in DPI\n"
		"plus - zoom in\n"
		"minus - zoom out\n"
		"[ - rotate counter-clockwise\n"
		"] - rotate clockwise\n"
		"arrow keys - scroll in small increments\n"
		"h, j, k, l - scroll in small increments\n"
		"\n"
		"b - smart move backward\n"
		"space - smart move forward\n"
		"comma or page up - go backward\n"
		"period or page down - go forward\n"
		"g - go to first page\n"
		"G - go to last page\n"
		"[number] g - go to page number\n"
		"[number] b, space, comma, period - that many times\n"
		"\n"
		"m - save current location in history\n"
		"t - go backward in history\n"
		"T - go forward in history\n"
		"Alt+left, Alt+right - the same as t and T\n"
		"[number] m - save current location in numbered bookmark\n"
		"[number] t - go to numbered bookmark\n"
		"\n"
		"/ - search for text forward\n"
		"? - search for text backward\n"
		"n - repeat search\n"
		"N - repeat search in reverse direction\n"
		"Esc - back to the window alone: clear the search, deselect the annotation, close the panels on the right and the page boxes\n"
		"\n"
		"In a text field:\n"
		"arrow keys, Home, End - move the caret; with Shift, select\n"
		"Control+left, Control+right - move by a word\n"
		"Control+A, Control+E - to the start, to the end\n"
		"Control+W - delete the word before the caret\n"
		"Control+U - delete everything\n"
		"Control+C, Control+X, Control+V - copy, cut, paste\n"
		"Return - accept; Esc - cancel\n"
		"On macOS the input method takes the keys first, so that Japanese can be typed."
		,
		"マウスの中ボタン（ホイールのボタン）で，表示位置を動かします．"
		"右ボタンで文字を選ぶと，クリップボードにコピーします．Controlを押していると単語単位，ControlとShiftでは行単位，Shiftでは矩形で選びます．"
		"ホイールはスクロールで，Controlを押しながら回すと拡大・縮小です．"
		"キーの前に数を打つと，それが引数になります．"
		"\n"
		"\n"
		"F1 - この説明を表示\n"
		"` F12 - JavaScriptのコンソールを表示\n"
		"i - 文書の情報を表示\n"
		"o - 目次を表示\n"
		"u - 取り消しの履歴を表示\n"
		"Y - レイヤーの一覧を表示\n"
		"a - 注釈の編集パネルを表示\n"
		"D - 解析パネルを表示（ページが描くもの，フォント，印刷用チェック，文書の構造）\n"
		"s - 表示の設定（ダークとライト，書体，文字の大きさ）\n"
		"R - 墨消しの編集パネルを表示\n"
		"x - マウスの座標を表示\n"
		"L - リンクを強調\n"
		"F - フォームのフィールドを強調\n"
		"r - ファイルを読み込み直す\n"
		"Tab - 書き換わったファイルを読み込み直したあと：最初に開いた版と今の版を交互に表示する\n"
		"O - 新旧の比較のパネルを出す／しまう\n"
		"S - ファイルを保存（PDFのみ）\n"
		"q - 終了\n"
		"\n"
		"< - 電子書籍の文字を小さく\n"
		"> - 電子書籍の文字を大きく\n"
		"[数] < または > - 電子書籍の文字の大きさを指定\n"
		"B - ページボックスを線で表示：すべて，TrimBox，CropBox，BleedBox，ArtBox，MediaBoxの順\n"
		"X - 文字と図版の枠：ページと枠，枠だけ，なし，の順\n"
		"K - 枠を表示しているとき：文字のボディー，インク境界，両方，の順\n"
		"V - 枠を表示しているとき：図形（パス）の枠を出す／しまう\n"
		"P - ページを原寸で表示（紙の上と同じ大きさ）\n"
		"d - 見開きで表示（開いた本と同じ2ページ）．隣のページをクリックすると，そちらが操作の対象になる\n"
		"M - 見開きのあいだ：奇数ページを右（左綴じの本）に置くか，左に置くか\n"
		"A - アンチエイリアスの切り替え\n"
		"[数] A - アンチエイリアスの段階を指定\n"
		"I - 色の反転の切り替え\n"
		"C - 色味をつけた表示の切り替え\n"
		"E - ICCカラーマネジメントの切り替え\n"
		"e - 特色のエミュレーションの切り替え\n"
		"c - 文書のCSSとユーザーのCSSの切り替え\n"
		"\n"
		"f - 全画面表示\n"
		"w - ウィンドウをページの大きさに合わせる\n"
		"W - 幅に合わせる\n"
		"H - 高さに合わせる\n"
		"Z - ページ全体を表示\n"
		"z - 拡大率を元に戻す\n"
		"[数] z - 表示の解像度（DPI）を指定\n"
		"プラス - 拡大\n"
		"マイナス - 縮小\n"
		"[ - 左に回転\n"
		"] - 右に回転\n"
		"矢印キー - 少しずつスクロール\n"
		"h, j, k, l - 少しずつスクロール\n"
		"\n"
		"b - 前へ（読む順に戻る）\n"
		"スペース - 次へ（読む順に進む）\n"
		"コンマまたはPage Up - 前のページ\n"
		"ピリオドまたはPage Down - 次のページ\n"
		"g - 最初のページ\n"
		"G - 最後のページ\n"
		"[数] g - 指定したページ\n"
		"[数] b，スペース，コンマ，ピリオド - その回数だけ繰り返す\n"
		"\n"
		"m - いまの位置を履歴に保存\n"
		"t - 履歴を戻る\n"
		"T - 履歴を進む\n"
		"Alt+←，Alt+→ - tとTに同じ\n"
		"[数] m - いまの位置を番号つきのしおりに保存\n"
		"[数] t - 番号つきのしおりへ移動\n"
		"\n"
		"/ - 前方へ文字を検索\n"
		"? - 後方へ文字を検索\n"
		"n - 検索を繰り返す\n"
		"N - 逆向きに検索を繰り返す\n"
		"Esc - ウィンドウだけの状態に戻る（検索を消す．注釈の選択を外す．右のパネルとページボックスの表示を閉じる）\n"
		"\n"
		"入力欄の中：\n"
		"矢印キー，Home，End - カーソルを動かす．Shiftを押していると選択\n"
		"Control+←，Control+→ - 単語単位で動かす\n"
		"Control+A，Control+E - 先頭へ，末尾へ\n"
		"Control+W - カーソルの前の単語を消す\n"
		"Control+U - すべて消す\n"
		"Control+C，Control+X，Control+V - コピー，切り取り，貼り付け\n"
		"Return - 確定．Esc - 取り消し\n"
		"macOSでは，キーはまず入力メソッドに渡るので，日本語を入力できます．"
	},
};

static int table_sorted = 0;

static int cmp_pair(const void *a, const void *b)
{
	return strcmp(((const struct pair *)a)->en, ((const struct pair *)b)->en);
}

/* Which language: see smokeproof_choose_language, which the viewer shares with
 * "sptool inspect". */

int ui_set_language(const char *name)
{
	return smokeproof_choose_language(name);
}

int ui_language_is_japanese(void)
{
	return smokeproof_is_japanese();
}

const char *ui_tr(const char *text)
{
	struct pair key, *found;

	if (!text || !text[0] || !ui_language_is_japanese())
		return text;

	if (!table_sorted)
	{
		qsort(table, nelem(table), sizeof table[0], cmp_pair);
		table_sorted = 1;
	}

	key.en = text;
	key.ja = NULL;
	found = bsearch(&key, table, nelem(table), sizeof table[0], cmp_pair);
	if (found)
		return found->ja;

	/* To find text that has no translation yet. A number needs none. */
	if (getenv("SMOKEPROOF_LANG_DEBUG") && text[strspn(text, "0123456789")] != 0)
	{
		static const char *seen[256];
		static int nseen = 0;
		int i;
		for (i = 0; i < nseen; i++)
			if (seen[i] == text)
				return text;
		if (nseen < (int)nelem(seen))
			seen[nseen++] = text;
		fprintf(stderr, "untranslated: %s\n", text);
	}
	return text;
}
