/* The mixer (chip/rtl/audio.sv): 16 channels of 16-bit mono samples in memory. CC0. */
#pragma once
#include "fat.h"
struct sound { u at, bytes, rate, loop; };        /* at: multiple of 32; bytes: what is played, a multiple of 32 */
void sndPlay(u channel, const struct sound *s, u rate, u left, u right); /* rate 0 = the sound's own; volume 0-256 */
void sndVolume(u channel, u left, u right); void sndStop(u channel); static inline u sndPlaying(void) { return IO(0x80) & 0xFFFF; }
u sndWav(const char *path, u to, u room, struct sound *s); /* loads a WAV file (16 bit, mono). A name that ends with ~ is a loop, as in Endless Sky. Error number as in fat.h, 100 = not such a WAV file */
void sndSine(u to, struct sound *s, u size);      /* 1024 samples, one period */
