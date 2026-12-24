#include "wave.h"
#include "hda.h"
#include "ac97.h"

static short audioData[WAVE_MAX_FRAMES][2] __attribute__((aligned(128)));
static int volumePct=60,playing,audioFault;
static char audioTitle[256];
static U audioFrames,audioCount,audioPlayed;
static L audioStart;
static int audioAvailable(void) { return !audioFault && (hda.ready || busMaster); }
static char *audioName(void) {
  return hda.ready?"Intel HD Audio":busMaster?"AC97":"Unavailable";
}
static void audioInit(void) {
  L end=(L)(audioData+WAVE_MAX_FRAMES);
  hdInit(end);
  if (!hda.ready) acInit(end);
}
static void audioStop(void) {
  if (!playing) return;
  if (hda.running?!hdStop():!acStop()) {
    audioFault=1; // keep the DMA buffer pinned and do not reuse it
    return;
  }
  playing=0;
  memset(audioData,0,sizeof audioData);
}
static void audioSessionReset(void) {
  audioStop();
  audioFrames=audioCount=audioPlayed=hda.lastPosition=0;
  memset(audioTitle,0,sizeof audioTitle);
  volumePct=60;
}
static void audioPoll(void) {
  if (!playing || audioFault) return;
  int done=hda.running?hdFinished():!!(in(busMaster+22)&4);
  if (done || ticks-audioStart>100+audioFrames/480) {
    if (done && (busMaster || !hda.error)) audioPlayed++;
    audioStop();
  }
}
static void audioVolume(int percent) {
  volumePct=clamp(percent,0,100);
  if (!volumePct) audioStop();
}
static void audioInfo(void) {
  logline(audioName());
  logCount("HDA status      ",hda.error);
  logCount("Codec verbs     ",hda.commands);
  logCount("Output path     ",hda.ready?codec.length:0);
  logCount("Volume percent  ",volumePct);
  logCount("PCM frames      ",audioFrames);
  logCount("DMA byte offset ",hda.lastPosition);
  logCount("Submitted       ",audioCount);
  logCount("Completed       ",audioPlayed);
  logline(audioFault?"Audio fault":playing?"Playing":"Stopped");
}
static int audioFile(int id) {
  if (id<0 || id>=COUNT || nodes[id].type!=BIN || hidden(id)) {
    logline("Choose a WAV file in Files or Inbox");
    return 0;
  }
  Wave w;
  if (!waveOpen(&w,(B *)files[id],nodes[id].size)) {
    logline("Expected PCM16 WAV, 1 or 2 channels, 8 to 48 kHz");
    return 0;
  }
  audioStop();
  if (!audioAvailable()) { logline("No audio output");return 0; }
  audioFrames=waveDecode(&w,audioData,WAVE_MAX_FRAMES,volumePct);
  audioStart=ticks;
  playing=hda.ready?hdPlayback(audioData,audioFrames):acPlayback(audioData,audioFrames);
  if (!playing) {
    if (!hda.running) memset(audioData,0,sizeof audioData);
    else audioFault=1;
    logline("Cannot start DMA");
    return 0;
  }
  copy(audioTitle,nodes[id].name);
  audioCount++;
  logline("PCM16 stereo 48000 Hz");
  logCount("Submitted frames ",audioFrames);
  return 1;
}
static void audioPlay(char *path) {
  int id=resolve(path);
  if (id<0) id=idByName(INBOX,path);
  audioFile(id);
}
