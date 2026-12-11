/*
 * Atari TT build (PORT_STDL): STDL's SDL2 add-on has no SDL_mixer, so these
 * stand in for the few mixer calls dsl.c and sdl_midi.c make. Opening audio
 * always fails, and config.c sets FXDevice and MusicDevice to SC_Unknown on
 * this build, so the game runs silent and never reaches them.
 */
#ifndef AUDIOLIB__NOMIXER_H
#define AUDIOLIB__NOMIXER_H

#include <SDL2/SDL.h>

typedef struct Mix_Chunk Mix_Chunk;
typedef struct Mix_Music Mix_Music;

#define MIX_INIT_MID 0
#define MIX_DEFAULT_FORMAT AUDIO_S16LSB

#define Mix_Init(flags) (flags)
#define Mix_GetError() "SDL_mixer is not available"
#define Mix_OpenAudio(rate, format, channels, chunk) (-1)
#define Mix_CloseAudio() ((void)0)
#define Mix_RegisterEffect(chan, f, d, arg) 0
#define Mix_QuickLoad_RAW(mem, len) ((Mix_Chunk *)0)
#define Mix_PlayChannel(chan, chunk, loops) (-1)
#define Mix_HaltChannel(chan) 0
#define Mix_FreeChunk(chunk) ((void)0)
#define Mix_VolumeMusic(volume) ((void)(volume))
#define Mix_PlayingMusic() 0
#define Mix_PausedMusic() 0
#define Mix_ResumeMusic() ((void)0)
#define Mix_PauseMusic() ((void)0)
#define Mix_HaltMusic() 0
#define Mix_LoadMUS_RW(rw, freesrc) ((Mix_Music *)0)
#define Mix_PlayMusic(music, loops) (-1)

#endif
