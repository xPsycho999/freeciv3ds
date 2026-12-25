#ifndef AUDIO_H
#define AUDIO_H

typedef enum {
    SOUND_ILLEGAL = 0,
    SOUND_FOOT,
    SOUND_TREAD,
    SOUND_THOVER,
    SOUND_INH2O,
    SOUND_WOODBRK,
    SOUND_LRGCAN,
    SOUND_MEDCAN,
    SOUND_MORTAR,
    SOUND_SMLEXPL,
    SOUND_LRGEXPL,
    SOUND_MGHEAVY,
    SOUND_MGBAR1,
    SOUND_MGBAR2,
    SOUND_SPLASH,
    SOUND_COMPLETE,
    SOUND_FANFARE,
    SOUND_FANFAREHAPPY,
    SOUND_WAKEUP,
    SOUND_WALL01,
    SOUND_METBRK,
    SOUND_MUSIC,
    SOUND_COUNT
} SoundID;

typedef enum {
    AUDIO_OK,
    AUDIO_NO_FIRMWARE, // sdmc:/3ds/dspfirm.cdc is missing
    AUDIO_FAILED
} AudioStatus;

// Unless this returns AUDIO_OK, the game is silent and the calls below do nothing.
AudioStatus audio_init(void);
void audio_exit(void);
void audio_play(SoundID id);
void audio_stop_music(void);

// Thread-safe circular queue accessed by the server thread
void fc3ds_queue_audio_event(int event_type, int arg1, int arg2);
void audio_pump(void);
// What such an event sounds like, or SOUND_COUNT for nothing. It needs the rules of the game.
SoundID audio_sound_for(int event_type, int arg1, int arg2);

#endif // AUDIO_H
