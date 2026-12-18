# OUTBREAK BENCH — ゾンビ襲来 都市防衛シネマティック・ベンチマーク

日本の大都市（架空の「東都」）にゾンビの大群が侵入し、**自衛隊**と**自警団（銃火器）**が市街地で迎え撃つ ―― その戦闘を映画のようなカメラワークで描画する、**Android / Windows** 向けの 3D ベンチマークです。

* **モデルはすべて自前（手続き生成）**：人物・武器・戦車・ヘリ・ビル群・看板まで全てコードで生成します。外部のモデルやテクスチャのファイルはありません（同梱は日本語フォントと看板文字のビットマップのみ）。
* **グラフィックスAPIは Vulkan 1.0 コアのみ**：ベンダー拡張を一切使いません。全 GPU で同じパス・同じシェーダーを実行します。
* **全ての CPU コアをフル活用**：ワーカースレッドを論理コア数ぶん起動し、Intel / AMD / Qualcomm / MediaTek / Samsung / Google などの big.LITTLE・ハイブリッド（P/E）・64 コア超（プロセッサグループ）を区別なく使い切ります。
* **決定論的**：シミュレーションは固定ステップ・固定乱数で、どの端末でも**完全に同じ映像**を描画します（CPU テストは結果のチェックサム一致も検証）。

> English: *Outbreak Bench* is a cinematic 3D benchmark for Android and Windows (x64 / ARM64). A zombie outbreak hits a Japanese metropolis while the JSDF and armed vigilante groups fight back; the scene is rendered with film-style camera work. Everything is generated procedurally, the renderer uses only Vulkan 1.0 core features (no vendor extensions) and the CPU test and the simulation use every logical core.

---

## ダウンロード / ビルド

GitHub Actions（`.github/workflows/outbreak-bench.yml`）が次の成果物を作ります。

| 成果物 | 内容 |
| --- | --- |
| `OutbreakBench-windows-x64` | Windows 10/11 x64 の `OutbreakBench.exe`（静的 CRT、DLL 不要） |
| `OutbreakBench-windows-ARM64` | Windows 11 on ARM（Snapdragon X など）用 |
| `OutbreakBench-android` | `app-release.apk`（arm64-v8a / armeabi-v7a / x86_64、デバッグ鍵で署名済み・サイドロード用） |

必要なもの：**Vulkan 1.0 対応の GPU とドライバ**（Windows: `vulkan-1.dll` を含む最新の GPU ドライバ / Android 8.0（API 26）以上で Vulkan 1.0 対応端末）。

### ビルド方法

```bash
# Windows（Visual Studio 2022）
cmake -S . -B build -A x64          # ARM64 は -A ARM64
cmake --build build --config Release --parallel
#  -> build/Release/OutbreakBench.exe

# Android（JDK 17、Android SDK、NDK 27.2.12479018、CMake 3.22.1）
cd android && ./gradlew assembleRelease
#  -> android/app/build/outputs/apk/release/app-release.apk

# Linux（ヘッドレス：CI・動作確認用。ソフトウェア Vulkan の lavapipe でも動作）
cmake -S . -B build -G Ninja && cmake --build build
./build/outbreakbench_cli --auto --mode full --preset lite --exit
```

シェーダー（GLSL → SPIR-V）と UI フォント／看板のアトラスは生成済みのデータとして `src/gen/` に含まれており、通常のビルドに Python や glslang は不要です（再生成: `tools/build_shaders.py`, `tools/gen_atlas.py`, `tools/gen_icon.py`）。

---

## 使い方

起動するとメニューが表示されます（背景はライブのシミュレーション映像）。

| テスト | 内容 |
| --- | --- |
| **総合ベンチマーク** | グラフィックス ＋ CPU（推奨）。総合スコアを算出します |
| グラフィックスのみ | シネマティック描画テスト（約 2 分の映像を、**可能な限り高速に**描画して時間を測る） |
| CPUのみ | 全コア群衆シミュレーション。シングルコア → マルチコアの順に同一のシナリオを実行 |
| ストレステスト | 総合テストを連続実行（既定 10 回）して、スコアの安定性（サーマルスロットリング）を測る |

操作：マウス / タッチでボタン、キーボード `↑↓`＝テスト選択、`←→`＝プリセット、`Enter`＝開始、`Esc`／戻る＝中断・終了。Windows では `F11` または `Alt+Enter` で全画面（枠なしウィンドウ）切替。

### プリセット

プリセットが変えるのは**解像度・影の解像度・群衆の数・パーティクル密度だけ**です（コードパスは同一）。守備側の人数（自衛隊 36、自警団 42）は全プリセット共通で、カメラワークは同じです。

| プリセット | 内部解像度 | 影 | 群衆（ゾンビ） | パーティクル | CPU テスト規模 |
| --- | --- | --- | --- | --- | --- |
| Lite | 1280×536 | 1024 | 1,000 | 24,000 | 20,000 体 |
| **Standard**（基準） | 1920×804 | 2048 | 1,800 | 40,000 | 45,000 体 |
| Extreme | 2560×1072 | 4096 | 4,200 | 100,000 | 120,000 体 |

内部解像度は映画のシネマスコープ（2.39:1）で、ウィンドウ／画面の大きさには依存しません（表示用の拡大だけが画面サイズで変わります）。

---

## テストの中身

### グラフィックステスト（102 秒・3,060 フレーム・12 ショット）

固定タイムステップ（1/30 秒）の完全な決定論的映像を、**フレームリミッタなし**で描画します。スコアは平均 FPS ＋ 1%LOW。ショット一覧：

1. 空撮（都市の俯瞰）
2. 阻止線（自衛隊のバリケードをドリー）
3. 射手（ライフルマンのクローズアップ）
4. クレーン（クレーンアップで戦場を見せる）
5. 戦車（砲撃する戦車の周囲を周回）
6. 東側防衛線（自警団のバリケード）
7. 交差点（真上からの俯瞰）
8. ヘリ（ヘリコプター視点）
9. バレットタイム（突進するゾンビが残骸を跳び越え、ヘッドショットを受ける瞬間をスローモーションで）
10. 突破（バリケード突破）
11. 炎上（燃える大通り）
12. 夜明け（朝日の中でのプルバック）

描画：リバース Z（無限遠）の D32 深度、3 カスケードシャドウ、クラスタードフォワードライティング（最大 768 の動的ライト：マズルフラッシュ・街灯・ネオン・サーチライト・炎）、スキニングされた数千体のインスタンシング、パーティクル（煙・炎・火花・曳光弾・雨）、ブルーム、被写界深度、モーションブラー、色収差、ACES トーンマップ、FXAA、HUD。

### CPUテスト

固定カメラで数千〜数万体の群衆シミュレーション（流れ場による経路探索・近傍探索・戦闘判定・パーティクル・ライト）と全員のアニメーション姿勢計算（スキニング用の行列生成）を実行します。**GPU は使いません。**

* まずシングルコア（1 スレッド）、次に全論理コアで**同一のシナリオ**を実行
* ジョブシステムが動的チャンク分配で、速いコアにも遅いコアにも仕事を配ります（big.LITTLE・ハイブリッド CPU 対応）
* 同一の最初の N ティックの結果チェックサムを比較し、**マルチスレッドでも結果が一致する**ことを確認（`結果の一致 OK`）
* スケーリング倍率・並列効率・スレッドごとの稼働率を表示

---

## スコア

```
グラフィックス = round(100 × (0.85 × 平均FPS + 0.15 × min(1%LOW FPS, 平均FPS)))
CPU（マルチ / シングル） = round(エージェント更新数/秒 ÷ 1000)
総合 = round(1 / (0.7 / グラフィックス + 0.3 / CPUマルチ))     （加重調和平均）
```

* スケールは**基準機で校正していない固定定数**です。スコアは**同じバージョン・同じプリセット**どうしでのみ比較してください。
* `--frames` で途中打ち切りした実行はグラフィックススコアが 0（無効）になり、ソフトウェアレンダラー（CPU 描画）で実行した場合は結果画面と JSON に注意書きが付きます。
* 結果は JSON で保存されます（Windows: `%LOCALAPPDATA%\OutbreakBench\results\`、Android: `Android/data/com.outbreakbench.app/files/results/`、Linux: `--data` で指定したディレクトリ）。システム情報（OS・端末・SoC・CPU クラスタ構成・GPU・ドライバ）、全統計値、ショット別 FPS、FPS 推移を含みます。

---

## 公平性（SoC・GPU ベンダーによる有利不利をなくすための方針）

* **Vulkan 1.0 コアのみ**＋ `VK_KHR_swapchain` ＋ プラットフォームのサーフェス拡張。ベンダー拡張・ベンダー固有の分岐・ドライバ名による設定切替は一切ありません。
* 全 GPU で**同じレンダーパス・同じパイプライン・同じシェーダー**。サンプラー等の設定は固定です（影のリニアフィルタ可否だけは、対応していない GPU のためのフォールバック）。
* **FPS は画面のリフレッシュレートに縛られません**：フレームは常に最速で描画し、スワップチェーンへの提示は FIFO ＋ノンブロッキング取得（取れないフレームは提示だけを省略）。
* CPU は**全論理コア**を使用（Windows のプロセッサグループ対応、EcoQoS 無効化、Android の big.LITTLE を区別しない動的分配）。シミュレーションは `-ffp-contract=off`（FMA 融合なし）・自前の多項式三角関数・PCG 乱数で、**x86 と ARM で同一の結果**になります。
* ウォームアップ（40 フレーム）後に映像を最初からやり直し、パイプラインキャッシュやシェーダーのコンパイルが計測に混ざらないようにしています。

---

## コマンドライン（Windows / Linux）と Android の自動実行

```
--preset lite|standard|extreme   プリセット
--mode full|gfx|cpu|stress       実行するテスト
--auto                           起動直後に開始
--exit                           自動実行の完了後に終了
--threads N                      ワーカースレッド数（既定: 全論理コア）
--gpu N                          Vulkan デバイス番号（既定: 自動。環境変数 OB_GPU でも指定可）
--loops N                        ストレステストの回数（既定 10）
--data DIR                       設定・結果の保存先
--validate                       Vulkan 検証レイヤーを有効化
--headless                       ウィンドウなし（オフスクリーン）で実行
--size WxH                       ウィンドウのクライアントサイズ / オフスクリーンの表示サイズ
--fullscreen                     Windows: 枠なし全画面で開始
--frames N / --shots DIR / --shot-times t1,t2,...   テスト用（途中打ち切り・スクリーンショット）
```

Android では同じ文字列を intent extra `args` で渡せます：

```bash
adb shell am start -n com.outbreakbench.app/.MainActivity --es args "--preset standard --mode full --auto"
adb pull /sdcard/Android/data/com.outbreakbench.app/files/results/
```

---

## ソースの構成

```
src/core      数学・ジョブシステム（全コア）・システム情報（CPU/SoC/コア構成）・ログ
src/gfx       Vulkan バックエンド（ローダー・デバイス・レンダラー・UI バッチ）
src/assets    手続き生成：テクスチャ・都市・人型/武器/車両/ヘリ・看板
src/sim       決定論的シミュレーション（群衆・戦闘・パーティクル・ライト・イベント）
src/camera    ディレクター（12 ショットのカメラワーク・時間帯・天候・スローモーション）
src/bench     プリセット・グラフィックステスト・CPU テスト・スコア・JSON レポート
src/app       アプリ（起動・メニュー・結果画面・UI）
src/platform  Windows / Android / Linux の入口
shaders       GLSL ソース（SPIR-V は src/gen に生成済み）
android       Gradle プロジェクト（NativeActivity ＋ 薄い Java ラッパー）
```

---

## 検証状況と制限

開発環境（Linux コンテナ）で次を確認しています。

* Linux ヘッドレス（Mesa lavapipe ソフトウェア Vulkan）で、起動 → メニュー → 全 12 ショットの映像 → CPU テスト（シングル/マルチ・結果一致）→ 結果表示 → JSON 保存までの一連の流れ
* プリセット変更（レンダラー再構築）と、メモリ不足時の自動フォールバック
* Windows x64 / ARM64（MSVC、GitHub Actions）と Android（arm64-v8a / armeabi-v7a / x86_64）のビルド

**実機での動作確認は行えていません**（Windows / Android 実機のウィンドウ・入力・スワップチェーン・各 GPU ドライバ）。スコアのスケールも未校正です。実機で問題があれば、`--validate` のログや結果 JSON と共にご報告ください。

## ライセンス・クレジット

* 本プロジェクトのコード自体のライセンスは、リポジトリ所有者が別途定めてください。
* UI 用ビットマップフォントは **Noto Sans CJK**（SIL Open Font License 1.1）から生成しています。
* `third_party/stb`（stb_image: パブリックドメイン / MIT）、`third_party/vulkan`（Khronos Vulkan ヘッダー: Apache-2.0 / MIT）。
* 登場する名称（東都、各店舗・看板など）はすべて架空のものです。実在の団体・部隊・企業とは関係ありません。
