# moon-clock-pet ブランチ

M5Stack StopWatch（円形AMOLED）向けに、月齢時計とペット育成を追加した派生ブランチです。
元のリポジトリ（Corvelis/stackchan-pet-fw）をforkして作っています。

## 追加した機能

- **月齢時計**: 月の満ち欠け、季節ごとの日の出・日の入りに合わせた空の色（夕焼け、夜）。
  雨・雪・葉・花びらの演出。
- **ペット（Clawd）**: 月の上で跳ねます。3日ごとにキャラが交代します。
  3日間の平均機嫌が30以下ならコウモリかキノコ、15以下ならドクロ頭巾の猫に進化します。
  1:00〜6:00は寝姿になります。青いロボは1分ごとに車へ変形します。
- **お世話**: 7・12・18時におなかが空き、うんちは最大3つ。ごはん、トイレ、薬のボタンがあります。
  機嫌（0〜100）は体の色で表れます（黒、紫、オレンジ、黄、ピンクの順に良くなる）。
  お菓子は1日350kcalを超えると太り、機嫌が下がります。200歩ごとに機嫌+1。なでても上がります。
  状態は本体に保存されます。
- **アラーム**: 日〜土の曜日ごとに時刻とON/OFFを設定できます。
- **その他**: 20秒で画面が消えます（充電中は消えません）。持ち上げて水平にすると点灯します。
  日本語フォントはひらがな・カタカナだけに絞っています（漢字は表示されません）。

## 操作

| 操作 | 動作 |
| --- | --- |
| ボタンA（時計画面） | お菓子を1つ落とす |
| ボタンB | 画面のON/OFF |
| A+B を1秒長押し | 情報画面の表示/非表示 |
| 左右スワイプ | ページ切替（時計、ポモドーロ、アラーム、設定） |
| 設定ページ | SET TIME、RESET BODY、WI-FI RECONNECT、RESET MOOD、CARE TEST、PET TEST |

時刻合わせは設定ページの SET TIME から行います。

## ビルドと書き込み

```
pio run -e m5stack-stopwatch
pio run -e m5stack-stopwatch -t upload
```

注意:

- `src/AiBackendClient.*` はこのブランチに含めていません。手元に未追跡で置いている場合は、
  ビルド前に退避してください。
- 書き込み前に、本体のシリアルポートを他のアプリが掴んでいないか確認してください。
  接続エラーのときは、ケーブルを挿し直すか、リセットボタンを約3秒押してから再実行します。

## 主なファイル

| ファイル | 内容 |
| --- | --- |
| `src/MoonClockView.h/.cpp` | 時計・空・月・お世話・アラームの本体 |
| `src/MoonClockCharacter.h` | Clawdのドット絵 |
| `src/MoonClockPets.h` | 他のペット（うさぎ、ロボ、ひつじ、くま、コウモリ、キノコ、猫） |
| `src/MoonClockRobot.h` | ロボと車の各コマ |
| `src/MoonClockSleep.h` | 寝姿のコマ |
| `src/MoonClockMoonTexture.h`, `MoonClockSky.h` | 月と空の画像データ |
| `src/MoonClockJaFont.h/.cpp` | 日本語フォントの縮小版 |

## ブランチの扱い方

- 開発は `moon-clock-pet` で行い、元のプロジェクトの `main` へは直接出しません。
- 元のプロジェクトの更新を取り込む場合:

```
git remote add upstream https://github.com/Corvelis/stackchan-pet-fw.git
git fetch upstream
git merge upstream/main
```

  `main.cpp`、`FaceController.cpp`、`AudioController.*`、`platformio.ini` は私たちも変更しているため、
  衝突したら両方の変更を残すように解決してください。
- ライセンスはMIT（元のプロジェクトと同じ）です。`LICENSE` は消さないでください。
