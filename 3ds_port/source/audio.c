#include "audio.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "events.h"
#include "unittype.h"

static const char *s_sound_filenames[SOUND_COUNT] = {
    [SOUND_ILLEGAL] = "romfs:/data/stdsounds/illegal.wav",
    [SOUND_FOOT] = "romfs:/data/stdsounds/foot3.wav",
    [SOUND_TREAD] = "romfs:/data/stdsounds/Tread.wav",
    [SOUND_THOVER] = "romfs:/data/stdsounds/THover.wav",
    [SOUND_INH2O] = "romfs:/data/stdsounds/inh2o.wav",
    [SOUND_WOODBRK] = "romfs:/data/stdsounds/woodbrk.wav",
    [SOUND_LRGCAN] = "romfs:/data/stdsounds/LrgCan.wav",
    [SOUND_MEDCAN] = "romfs:/data/stdsounds/MedCan.wav",
    [SOUND_MORTAR] = "romfs:/data/stdsounds/Mortar.wav",
    [SOUND_SMLEXPL] = "romfs:/data/stdsounds/SmlExpl.wav",
    [SOUND_LRGEXPL] = "romfs:/data/stdsounds/LrgExpl.wav",
    [SOUND_MGHEAVY] = "romfs:/data/stdsounds/MgHeavy.wav",
    [SOUND_MGBAR1] = "romfs:/data/stdsounds/MgBar1.wav",
    [SOUND_MGBAR2] = "romfs:/data/stdsounds/MgBar2.wav",
    [SOUND_SPLASH] = "romfs:/data/stdsounds/Splash.wav",
    [SOUND_COMPLETE] = "romfs:/data/stdsounds/complete.wav",
    [SOUND_FANFARE] = "romfs:/data/stdsounds/fanfare.wav",
    [SOUND_FANFAREHAPPY] = "romfs:/data/stdsounds/fanfarehappy.wav",
    [SOUND_WAKEUP] = "romfs:/data/stdsounds/wakeup.wav",
    [SOUND_WALL01] = "romfs:/data/stdsounds/wall01.wav",
    [SOUND_METBRK] = "romfs:/data/stdsounds/metbrk.wav",
    [SOUND_MUSIC] = "romfs:/data/stdsounds/CullamBruce-Lockhart--Dawning_Fanfare.wav"
};

typedef struct {
    u8 *data;
    u32 size;
    u32 sample_rate;
    u16 channels;
    ndspWaveBuf wave_buf;
} SoundAsset;

static SoundAsset s_sounds[SOUND_COUNT];

#define AUDIO_QUEUE_SIZE 64

typedef struct {
    int event_type;
    int arg1;
    int arg2;
} AudioEvent;

static AudioEvent s_audio_queue[AUDIO_QUEUE_SIZE];
static volatile int s_audio_head = 0;
static volatile int s_audio_tail = 0;

static u8* load_wav(const char* path, u32* out_size, u32* out_rate, u16* out_channels) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        printf("audio: failed to open WAV %s\n", path);
        return NULL;
    }

    char riff[4];
    if (fread(riff, 1, 4, f) != 4 || memcmp(riff, "RIFF", 4) != 0) {
        fclose(f);
        return NULL;
    }

    fseek(f, 8, SEEK_SET); // skip size
    char wave[4];
    if (fread(wave, 1, 4, f) != 4 || memcmp(wave, "WAVE", 4) != 0) {
        fclose(f);
        return NULL;
    }

    u32 rate = 22050;
    u16 channels = 1;
    u32 data_size = 0;
    u8* data_buf = NULL;

    while (1) {
        char chunk_id[4];
        u32 chunk_size;
        if (fread(chunk_id, 1, 4, f) != 4) break;
        if (fread(&chunk_size, 4, 1, f) != 1) break;

        if (memcmp(chunk_id, "fmt ", 4) == 0) {
            u16 format_type;
            if (fread(&format_type, 2, 1, f) == 1 &&
                fread(&channels, 2, 1, f) == 1 &&
                fread(&rate, 4, 1, f) == 1) {
                // fmt chunk read successfully
            }
            fseek(f, chunk_size - 8, SEEK_CUR); // skip rest of fmt
        } else if (memcmp(chunk_id, "data", 4) == 0) {
            data_size = chunk_size;
            data_buf = (u8*)linearAlloc(data_size);
            if (data_buf) {
                if (fread(data_buf, 1, data_size, f) != data_size) {
                    linearFree(data_buf);
                    data_buf = NULL;
                }
            } else {
                printf("audio: linearAlloc failed for %u bytes\n", (unsigned int)data_size);
            }
            break; // Done reading data
        } else {
            fseek(f, chunk_size, SEEK_CUR);
        }
    }

    fclose(f);

    if (data_buf) {
        *out_size = data_size;
        *out_rate = rate;
        *out_channels = channels;
        GSPGPU_FlushDataCache(data_buf, data_size);
        return data_buf;
    }
    return NULL;
}

static bool s_audio_ready = false;

AudioStatus audio_init(void) {
    Result rc = ndspInit();
    if (R_FAILED(rc)) {
        // ndsp runs Nintendo's DSP firmware, which each user has to dump from
        // their own console, so this is the usual reason for having no sound.
        bool have_firmware = access("sdmc:/3ds/dspfirm.cdc", F_OK) == 0;
        printf("audio: ndspInit failed (0x%08lX), dspfirm.cdc %s\n",
               (unsigned long)rc, have_firmware ? "present" : "missing");
        return have_firmware ? AUDIO_FAILED : AUDIO_NO_FIRMWARE;
    }
    s_audio_ready = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    
    // Reset and initialize all sounds
    for (int i = 0; i < SOUND_COUNT; i++) {
        s_sounds[i].data = load_wav(s_sound_filenames[i], &s_sounds[i].size, &s_sounds[i].sample_rate, &s_sounds[i].channels);
        if (s_sounds[i].data) {
            ndspWaveBuf *wb = &s_sounds[i].wave_buf;
            memset(wb, 0, sizeof(ndspWaveBuf));
            wb->data_vaddr = s_sounds[i].data;
            wb->nsamples = s_sounds[i].size / (s_sounds[i].channels * 2);
            wb->status = NDSP_WBUF_FREE;
        }
    }
    
    // Start background music loop
    audio_play(SOUND_MUSIC);
    return AUDIO_OK;
}

void audio_exit(void) {
    if (!s_audio_ready) {
        return;
    }
    s_audio_ready = false;
    ndspExit();
    for (int i = 0; i < SOUND_COUNT; i++) {
        if (s_sounds[i].data) {
            linearFree(s_sounds[i].data);
            s_sounds[i].data = NULL;
        }
    }
}

static int get_free_sfx_channel(void) {
    for (int i = 1; i < 8; i++) {
        if (!ndspChnIsPlaying(i)) {
            return i;
        }
    }
    // Fallback: round-robin
    static int s_last_channel = 1;
    s_last_channel = (s_last_channel % 7) + 1;
    return s_last_channel;
}

void audio_play(SoundID id) {
    if (id < 0 || id >= SOUND_COUNT || !s_sounds[id].data) {
        return;
    }
    
    if (id == SOUND_MUSIC) {
        ndspChnReset(0);
        ndspChnSetFormat(0, (s_sounds[id].channels == 2) ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(0, s_sounds[id].sample_rate);
        float mix[12] = {0};
        mix[0] = 0.4f; // Left volume
        mix[1] = 0.4f; // Right volume
        ndspChnSetMix(0, mix);
        
        ndspWaveBuf *wb = &s_sounds[id].wave_buf;
        wb->looping = true;
        ndspChnWaveBufAdd(0, wb);
    } else {
        int ch = get_free_sfx_channel();
        ndspChnReset(ch);
        ndspChnSetFormat(ch, (s_sounds[id].channels == 2) ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(ch, s_sounds[id].sample_rate);
        float mix[12] = {0};
        mix[0] = 1.0f; // Left volume
        mix[1] = 1.0f; // Right volume
        ndspChnSetMix(ch, mix);
        
        static ndspWaveBuf s_channel_wavebufs[8];
        s_channel_wavebufs[ch] = s_sounds[id].wave_buf;
        s_channel_wavebufs[ch].looping = false;
        ndspChnWaveBufAdd(ch, &s_channel_wavebufs[ch]);
    }
}

void audio_stop_music(void) {
    if (s_audio_ready) {
        ndspChnReset(0);
    }
}

void fc3ds_queue_audio_event(int event_type, int arg1, int arg2) {
    int next_head = (s_audio_head + 1) % AUDIO_QUEUE_SIZE;
    if (next_head == s_audio_tail) {
        return; // Full
    }
    s_audio_queue[s_audio_head] = (AudioEvent){ event_type, arg1, arg2 };
    __sync_synchronize();
    s_audio_head = next_head;
}

static SoundID map_move_sound(const char *sound_name) {
    if (!sound_name || sound_name[0] == '\0') return SOUND_FOOT;
    if (strcmp(sound_name, "m_armor") == 0) return SOUND_TREAD;
    if (strcmp(sound_name, "m_helicopter") == 0) return SOUND_THOVER;
    if (strcmp(sound_name, "m_generic") == 0) return SOUND_FOOT;
    if (strcmp(sound_name, "m_caravel") == 0 ||
        strcmp(sound_name, "m_carrier") == 0 ||
        strcmp(sound_name, "m_cruiser") == 0 ||
        strcmp(sound_name, "m_destroyer") == 0 ||
        strcmp(sound_name, "m_frigate") == 0 ||
        strcmp(sound_name, "m_galleon") == 0 ||
        strcmp(sound_name, "m_ironclad") == 0 ||
        strcmp(sound_name, "m_submarine") == 0 ||
        strcmp(sound_name, "m_transport") == 0 ||
        strcmp(sound_name, "m_trireme") == 0 ||
        strcmp(sound_name, "m_aegis_cruiser") == 0 ||
        strcmp(sound_name, "m_battleship") == 0) {
        return SOUND_INH2O;
    }
    return SOUND_FOOT;
}

static SoundID map_fight_sound(const char *sound_name) {
    if (!sound_name || sound_name[0] == '\0') return SOUND_WOODBRK;
    if (strcmp(sound_name, "f_armor") == 0) return SOUND_MORTAR;
    if (strcmp(sound_name, "f_alpine_troops") == 0 ||
        strcmp(sound_name, "f_marines") == 0 ||
        strcmp(sound_name, "f_paratroopers") == 0) {
        return SOUND_MGBAR2;
    }
    if (strcmp(sound_name, "f_fanatics") == 0 ||
        strcmp(sound_name, "f_partisan") == 0 ||
        strcmp(sound_name, "f_riflemen") == 0) {
        return SOUND_MGBAR1;
    }
    if (strcmp(sound_name, "f_fighter") == 0 ||
        strcmp(sound_name, "f_helicopter") == 0 ||
        strcmp(sound_name, "f_mech_inf") == 0 ||
        strcmp(sound_name, "f_stealth_fighter") == 0) {
        return SOUND_MGHEAVY;
    }
    if (strcmp(sound_name, "f_aegis_cruiser") == 0 ||
        strcmp(sound_name, "f_battleship") == 0 ||
        strcmp(sound_name, "f_cruiser") == 0) {
        return SOUND_LRGCAN;
    }
    if (strcmp(sound_name, "f_destroyer") == 0 ||
        strcmp(sound_name, "f_ironclad") == 0) {
        return SOUND_MEDCAN;
    }
    if (strcmp(sound_name, "f_artillery") == 0 ||
        strcmp(sound_name, "f_cannon") == 0) {
        return SOUND_SMLEXPL;
    }
    if (strcmp(sound_name, "f_bomber") == 0 ||
        strcmp(sound_name, "f_cruise_missile") == 0 ||
        strcmp(sound_name, "f_nuclear") == 0 ||
        strcmp(sound_name, "f_stealth_bomber") == 0) {
        return SOUND_LRGEXPL;
    }
    if (strcmp(sound_name, "f_caravel") == 0 ||
        strcmp(sound_name, "f_frigate") == 0 ||
        strcmp(sound_name, "f_galleon") == 0 ||
        strcmp(sound_name, "f_submarine") == 0 ||
        strcmp(sound_name, "f_transport") == 0 ||
        strcmp(sound_name, "f_trireme") == 0) {
        return SOUND_SPLASH;
    }
    return SOUND_WOODBRK;
}

void audio_pump(void) {
    while (s_audio_tail != s_audio_head) {
        // Acquire-side barrier pairing with fc3ds_queue_audio_event()'s
        // release barrier: guarantees this core observes the just-written
        // slot data, not just the bumped head, now that both threads may
        // be running on different physical cores (see fc3ds_server.c's
        // s_ev_parked comment for why a bare volatile isn't enough here).
        __sync_synchronize();
        AudioEvent ev = s_audio_queue[s_audio_tail];
        s_audio_tail = (s_audio_tail + 1) % AUDIO_QUEUE_SIZE;
        
        SoundID play_id = SOUND_COUNT;
        
        if (ev.event_type == 1001) { // CUSTOM_COMBAT
            struct unit_type *att = utype_by_number(ev.arg1);
            struct unit_type *def = utype_by_number(ev.arg2);
            if (att) {
                play_id = map_fight_sound(att->sound_fight);
            } else if (def) {
                play_id = map_fight_sound(def->sound_fight);
            }
        } else if (ev.event_type == 1002) { // CUSTOM_MOVE
            struct unit_type *ut = utype_by_number(ev.arg1);
            if (ut) {
                play_id = map_move_sound(ut->sound_move);
            }
        } else {
            switch (ev.event_type) {
            case E_BAD_COMMAND:
                play_id = SOUND_ILLEGAL;
                break;
            case E_TECH_GAIN:
            case E_TECH_LEARNED:
            case E_HUT_TECH:
            case E_CITY_BUILD:
                play_id = SOUND_COMPLETE;
                break;
            case E_REVOLT_START:
                play_id = SOUND_FANFARE;
                break;
            case E_REVOLT_DONE:
            case E_NEW_GOVERNMENT:
                play_id = SOUND_FANFAREHAPPY;
                break;
            case 1003: // CUSTOM_PLAYER_WAKE
                play_id = SOUND_WAKEUP;
                break;
            case E_IMP_SOLD:
                play_id = SOUND_METBRK;
                break;
            case 1004: // CUSTOM_ENTER_GAME
                play_id = SOUND_FANFARE;
                break;
            default:
                break;
            }
        }
        
        if (play_id < SOUND_COUNT) {
            audio_play(play_id);
        }
    }
}
