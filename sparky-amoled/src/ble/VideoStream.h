// The video stream: what the glass shows when a PC or a phone streams to it.
//
// WHY MJPEG AND NOT H.264
// H.264/HEVC need a decoder the ESP32-S3 does not have (no hardware decoder, and a
// software one does not fit in 320 KB of SRAM). MJPEG is a sequence of JPEGs, and
// this firmware already has JPEGDEC (the photo gallery uses it): the decode is free
// in code terms and runs out of PSRAM.
//
// THE FORMAT (a standard one: VLC, OBS, ffmpeg and any IP camera already speak it)
//   MJPEG over HTTP, multipart/x-mixed-replace:
//     --frame\r\nContent-Type: image/jpeg\r\nContent-Length: N\r\n\r\n<JPEG>\r\n
//   Two ways to use it:
//     PULL  the device connects to the source (a VLC/ffmpeg HTTP output):
//             vlc in.mp4 --sout="#transcode{vcodec=MJPG,vb=1200,scale=368}:std{access=http,mux=mpjpeg,dst=:8080/}"
//             /api/stream/open?url=http://192.168.100.68:8080/
//     PUSH  the source posts to the device (:8080/mjpe):
//             ffmpeg -i in.mp4 -f mpjpeg -q:v 6 -r 10 http://<device>:8080/mjpe
//   The audio is a second, independent stream: MP3, fed to the same Player
// (/stream.mp3, or ffmpeg -f mp3 to :8080/mp3).
//
// THE COST (the reason for the choices)
//   - a frame is decoded straight into a 322 KB PSRAM buffer and pushed to the panel
// in bands: no composition, no tile diff, no second copy.
//   - 368x448 JPEG at q=6 is ~15-20 KB; at 10 fps that is ~1.5 Mbit/s, which the
//   2.4 GHz link carries with the display DMA free.
//   - the decode is ~30-40 ms at 240 MHz: 10 fps is the ceiling.
#ifndef BLE_VIDEOSTREAM_H
#define BLE_VIDEOSTREAM_H

#include <stdint.h>

namespace VideoStream {

enum class State : uint8_t {
  OFF = 0,      // not initialized
  IDLE,         // initialized, waiting for a source
  CONNECTING,   // the pull connect is in progress
  LIVE,         // frames are arriving and being shown
  ERROR         // the source failed (the badge says so; the user can retry)
};

// ---- lifecycle ---------------------------------------------------------------------
void begin();  // allocates the PSRAM buffers and opens :8080 (push mode)
void end();    // stops the stream, closes the socket, releases the buffers
bool started();

// Pull: connects to an MJPEG URL and shows what comes out. Non-blocking: the frames
// are read in the loop (pump), one per call, so a slow source cannot freeze the
// glass — it just lowers the frame rate.
bool open(const char *url);
void close();
const char *url();

// ---- the pump ------------------------------------------------------------------------
// Called from the loop: reads at most one frame (no blocking for more than a few ms)
// and pushes it. Returns true when a frame was shown (the caller skips the draw).
bool pump(uint32_t nowMs);

// ---- the state -----------------------------------------------------------------------
State state();
const char *stateName();
const char *reason();   // why it failed ("" when it did not)
uint32_t frames();
uint32_t bytes();
uint32_t fps();
int width();
int height();

// ---- the audio half -------------------------------------------------------------------
// The audio is an independent stream: 16 kHz mono PCM (the same format the Player
// takes), pushed straight into the player ring. No decoder, no samplerate conversion:
// ffmpeg sends it with "-f s16le -ar 16000 -ac 1", which is the cheapest possible
// audio (32 kB/s = 256 kbit/s) and the only one that needs no codec RAM.
// A video without audio, and an audio without a video, both work.
bool audioOpen(const char *url);   // "" = wait for a push on :8080/pcm
void audioClose();
bool audioActive();
uint32_t audioBytes();
void audioPump();  // called from the loop: drains the audio socket into the Player

}  // namespace VideoStream

#endif