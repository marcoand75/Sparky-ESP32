// The MP3 player: the songs of the SD card, played by the same decoder the web UI
// uses. It is both an app of the launcher and the screen that appears when the web
// page starts a song.
//
// Controls are the three on-glass buttons: left = previous, centre = play/pause,
// right = next. The physical buttons keep their meaning (a long press is home);
// a short press on them changes the volume.
#ifndef UI_MUSICSCREEN_H
#define UI_MUSICSCREEN_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

struct Settings;

class MusicScreen {
 public:
  void begin(Settings *cfg) { cfg_ = cfg; }

  // Opens on the song that is playing, or on the first one when nothing is.
  void open();
  // The web page just started a song: open on it.
  void openAt(int index);
  void close();  // closing the player also stops the song (no background music)
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);
  void invalidate() { drawn_ = false; }  // the volume changed elsewhere (web)
  // Release the PSRAM buffers (the big cover). Called when the app closes: the next
  // open allocates them again. Without this the player keeps 32 KB of PSRAM forever.
  void release();
  void toggleCover() {
    coverFull_ = !coverFull_;
    coverDrawn_ = false;
    drawn_ = false;
    if (coverFull_) ensureBig();
  }

  // On-glass buttons.
  void prev();
  void next();
  void toggle();

  int index() const { return index_; }
  bool shuffle() const { return shuffle_; }
  void setShuffle(bool on) { shuffle_ = on; }

 private:
  void play(int index);
  void skip(int step);
  void clearEndedFlag();
  void ensureLoaded(uint32_t nowMs);  // reads the cached thumbnail, once per song
  void ensureBig();                   // the 184x184 cover for the full screen view
  void drawCoverFull(Canvas &c);      // the cover full screen + the live spectrogram
  void drawSpectrogram(Canvas &c);   // the only thing that moves, pushed alone
  // Title of a song: the ID3 tag when there is one, the file name (without the
  // extension) otherwise. The tag is read once, when the song is loaded.
  void titleAt(int index, char *out, int n) const;
  int currentIndex() const;  // index of the song that is playing, -1 if none
  int pickNext(int step);

  Settings *cfg_ = nullptr;
  bool open_ = false;
  int index_ = -1;
  bool shuffle_ = false;
  bool wasPlaying_ = false;
  uint32_t lastSwipeMs_ = 0;
  uint32_t lastTry_ = 0;   // when the thumbnail cache was last looked for
  // The page is drawn in two parts: the static furniture once, the progress on
  // every frame. Redrawing everything 7 times a second is what made the glass lag.
  bool coverFull_ = false;    // the cover full screen with the spectrogram
  bool coverDrawn_ = false;   // the cover is blitted once per visit
  bool drawn_ = false;
  int dIndex_ = -1, dCount_ = -1, dVol_ = -1;
  bool dPlay_ = false, dPause_ = false, dShuffle_ = false;
  char dTitle_[48] = {0};  // the title on the glass, to know when it changes
  char curSeen_[64] = {0}; // the file the decoder last reported ("" when stopped)
  bool dBigValid_ = false; // the big cover state the full screen page was drawn with
};

#endif
