# Trifolium

Windows 10 x64 向けの、エクスプローラーにタブバーを組み込む常駐アプリです。管理者権限やインストールは不要です。

## 使い方

Trifolium.exe を起動して、エクスプローラーを前面に出します。開いているウィンドウと新しく開いたウィンドウがタブ一覧に加わります。ウィンドウがなければエクスプローラーを開きます。ログイン時の自動起動は登録しません。

| 操作 | 動作 |
| --- | --- |
| Win+E または ＋ | エクスプローラーを開く |
| タブをクリック | そのウィンドウに切り替える |
| タブバー上でホイールを回す | 上で前のタブ、下で次のタブへ移動 |
| 左右にドラッグ | 表示順を変更 |
| × または中クリック | 対応する実際のウィンドウを閉じる |
| ▼ または通知領域のフォルダーアイコン | 一覧、一時停止、再開、終了 |

エクスプローラーのタイトルバー中央にタブを表示します。Windows のアプリ用ライト／ダーク設定に追従します。通常サイズのウィンドウから切り替えると移動先の位置とサイズを合わせます。起動時に既存のウィンドウをまとめ、選択中のウィンドウだけを表示します。切り替えでは最小化せず、ほかのウィンドウを一時的に非表示にします。一時停止や終了で再表示します。異常終了時の復元用にもう一つの Trifolium プロセスが待機します。移動先の元の位置は復元しません。

### タブを開くときと切り替えるとき

ホイールを連続で回した場合、最後の入力から85ミリ秒後に移動先のタブを一度だけ開きます。切り替え中は追加のホイール入力を無視します。▼ または通知領域のメニューで「ホイールでタブを切り替える」のチェックを外すと、その起動中だけ無効にできます。

＋を押すと「新しいタブ」を先に表示し、バックグラウンドで Windows にフォルダーを開くよう依頼します。読み込みが完了するまで、元のフォルダーの内容が表示されます。実際のウィンドウを検出するとタブ名を更新します。

各ウィンドウのタブバーは閉じるまで再利用します。同じ表示状態のタブに切り替えるときは、元のウィンドウを手前に残したまま次のウィンドウを背後で表示し、描画を待って切り替えます。最大化状態が異なる場合などは、Windows の通常の表示処理を使います。フォルダーの読み込み速度やシェル拡張によっては再描画が見える場合があります。

### Windhawk との併用と制限

通常モードでは各タブが explorer.exe のトップレベルウィンドウです。ファイル一覧やリボンなどは元のエクスプローラーが描画し、そこに適用された MOD は引き続き元のウィンドウを対象にできます。Trifolium は Windhawk の設定を変更しません。

- タブバーは表示中のエクスプローラーの子ウィンドウです。親の移動に合わせて Windows が直接移動します。タイトルバーを変更する MOD とは表示位置が重なることがあります。独自配色の読み取りには対応していません。
- 内部ではタブごとに元のウィンドウが残ります。ダイアログを表示中のウィンドウなどはまとめられない場合があります。すべての対象を一つのグループとして扱います。Windows 11 標準の各タブを個別に扱う機能はありません。
- エクスプローラーが背面で開いた場合は前面に出してください。狭いウィンドウではタブバーを非表示にします。
- ファイル選択ダイアログは対象外です。キーボード操作はエクスプローラー本来の動作です。

## タブの描画

Chromium のデスクトップ用タブの寸法・曲線・閉じるアイコン・ホバー表示を Win32 と Direct2D 向けに移植しました。Explorer のタイトルバーに合わせて高さを調整しています。Chromium 本体やブラウザーエンジンは含みません。

移植元は [TabStyle](https://github.com/chromium/chromium/blob/main/chrome/browser/ui/tabs/tab_style.cc)、[HorizontalTabStyleViews](https://github.com/chromium/chromium/blob/main/chrome/browser/ui/views/tabs/common/horizontal_tab_style_views.cc)、[TabCloseButton](https://github.com/chromium/chromium/blob/main/chrome/browser/ui/views/tabs/tab/tab_close_button.cc)、[layout_constants](https://github.com/chromium/chromium/blob/main/chrome/browser/ui/layout_constants.cc)、[close_weight500_custom.icon](https://github.com/chromium/chromium/blob/main/chrome/app/vector_icons/close_weight500_custom.icon) です。再配布の際は [Chromium のライセンス](CHROMIUM-LICENSE.txt) を同梱してください。

## 独立モード

`Trifolium.exe --standalone` で、IExplorerBrowser を使用する独立したファイルブラウザーが開きます。独立モードでは自動グループ化とテーマ追従は行いません。explorer.exe 専用 MOD の対象外です。

Ctrl+T で追加、Ctrl+Enter で選択フォルダーを別タブで開き、Ctrl+D で複製、Ctrl+W で閉じ、Ctrl+Shift+T で復元します。Ctrl+Tab で切り替え、タブのドラッグで並べ替えや切り離しができます。

## ビルドとテスト

Visual Studio 2022 Build Tools の MSVC x64 と Windows SDK を使用します。リポジトリのルートで実行してください。

```bat
build.cmd
out\Trifolium.exe
```

- `build.cmd native-test` の後に `out\native-test.exe` を実行すると、一時フォルダーを3つ作り、実際のエクスプローラーを開いて切り替えと復元を確認します。操作できるデスクトップで実行してください。テストではマウスカーソルを一時的に移動してテスト用タブをクリックします。実行中はマウス操作を控えてください。
- `build.cmd test` の後に `out\tests.exe` を実行すると、独立モードのテスト結果が `out\tests.log` に出力されます。

C++20 と Win32 を使用しています。Clover のバイナリや素材は含みません。
