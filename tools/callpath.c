/* SPDX-License-Identifier: MIT */
/*
 * The modem's sound arrives at input 2 of the Exynos 7870's digital mixer (s1402x). This switches it to the codec and the microphone to the modem, for as long as it runs.
 * A test program: it writes the registers through /dev/mem, so it needs root and a kernel that allows it. It plays silence itself, because the mixer only has power and a clock while something plays.
 * usage: callpath SECONDS [call|show]
 */
#include <aaudio/AAudio.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#define BASE 0x14880000
#define CMU 0x148d0000           /* clocks of the audio block */
#define CP_BCK 0x83c
#define POWER "/sys/devices/platform/soc@0/148f1000.audio-subsystem/14880000.audio-mixer/power/runtime_status"
enum { RSTB = 0, IN2_CTL1 = 4, IN2_CTL2 = 5, RMIX = 0xd, DIG_EN = 0xf, DMIX1 = 0x10, DOUTMX1 = 0x16, OUTCP1 = 0x1a, REGS = 0x1b };
static volatile sig_atomic_t stop;
static void on_signal(int s) { (void)s; stop = 1; }
static bool powered(void)
{
	char b[16] = "";
	int f = open(POWER, O_RDONLY);

	if (f >= 0) {
		if (read(f, b, sizeof(b) - 1) < 0)
			b[0] = 0;
		close(f);
	}
	return !strncmp(b, "active", 6);
}
static void show(volatile uint32_t *r, const char *what)
{
	printf("%s:", what);
	for (int i = 0; i < REGS; i++)
		printf(" %02x", r[i]);
	printf("\n");
}
static void set(volatile uint32_t *r, const uint32_t v[5])
{
	r[IN2_CTL2] = 0;                        /* I2S, 16 bit, 32 fs; the modem gives the clock */
	r[DIG_EN] = v[0];
	r[DMIX1] = v[1];
	r[RMIX] = v[2];
	r[DOUTMX1] = v[3];
	r[RSTB] = 1;                            /* the data path starts again after every change */
	r[RSTB] = 3;
}
int main(int argc, char **argv)
{
	int sec = argc > 1 ? atoi(argv[1]) : 5, m;
	bool call = argc > 2 && !strcmp(argv[2], "call");
	AAudioStreamBuilder *b;
	AAudioStream *s, *in = NULL;
	uint32_t gate = 0;
	volatile uint32_t *r, *c;
	uint32_t old[5];
	static int16_t zero[2 * 960];
	int64_t n0;

	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	if (AAudio_createStreamBuilder(&b) != AAUDIO_OK)
		return 1;
	AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
	AAudioStreamBuilder_setChannelCount(b, 2);
	AAudioStreamBuilder_setSampleRate(b, 48000);
	if (AAudioStreamBuilder_openStream(b, &s) != AAUDIO_OK || AAudioStream_requestStart(s) != AAUDIO_OK) {
		fprintf(stderr, "no playback\n");
		return 1;
	}
	for (int i = 0; i < 100 && !powered(); i++)
		AAudioStream_write(s, zero, 960, 100000000);
	if (!powered()) {
		fprintf(stderr, "the mixer has no power\n");
		return 1;
	}
	/* the microphone's way through the codec is only on while something records. What is recorded then is the call: the modem's sound on top of the microphone's */
	AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_INPUT);
	AAudioStreamBuilder_setInputPreset(b, AAUDIO_INPUT_PRESET_UNPROCESSED);
	if (AAudioStreamBuilder_openStream(b, &in) != AAUDIO_OK || AAudioStream_requestStart(in) != AAUDIO_OK)
		fprintf(stderr, "no recording\n");
	for (int i = 0; i < 25; i++)
		AAudioStream_write(s, zero, 960, 100000000);
	if ((m = open("/dev/mem", O_RDWR | O_SYNC)) < 0 || (r = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, BASE)) == MAP_FAILED) {
		perror("/dev/mem");
		return 1;
	}
	if ((c = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, CMU)) != MAP_FAILED) {
		printf("clock of the mixer %x, of the modem %x\n", c[0x830 / 4], c[CP_BCK / 4]);
	}
	show(r, "before");
	old[0] = r[DIG_EN]; old[1] = r[DMIX1]; old[2] = r[RMIX]; old[3] = r[DOUTMX1];
	if (call) {
		gate = c[CP_BCK / 4];
		c[CP_BCK / 4] = gate | 1;
		set(r, (const uint32_t[5]){ 0x0a, 0x88, 0x88, 0x0a });
		show(r, "call  ");
	}
	n0 = AAudioStream_getFramesRead(s);
	for (int i = 0, k = 0; i < sec * 50 && !stop; i++) {
		static int16_t v[2 * 4800];
		static double sum[2];
		int n;

		AAudioStream_write(s, zero, 960, 100000000);
		while (in && (n = AAudioStream_read(in, v, 4800, 0)) > 0) {
			for (int q = 0; q < 2 * n; q++)
				sum[q & 1] += (double)v[q] * v[q];
			k += n;
		}
		if (i % 50 == 49 && k) {        /* only how loud, nothing is kept */
			printf("%3d s: %6.1f %6.1f dB\n", (i + 1) / 50, 10 * log10(sum[0] / k / 1073741824 + 1e-12), 10 * log10(sum[1] / k / 1073741824 + 1e-12));
			fflush(stdout);
			sum[0] = sum[1] = k = 0;
		}
	}
	printf("played %lld frames in %d s, %d underruns\n", (long long)(AAudioStream_getFramesRead(s) - n0), sec, AAudioStream_getXRunCount(s));
	if (call && powered()) {
		show(r, "end   ");
		set(r, old);
		c[CP_BCK / 4] = gate;
		show(r, "after ");
	}
	if (in) {
		AAudioStream_requestStop(in);
		AAudioStream_close(in);
	}
	AAudioStream_requestStop(s);
	AAudioStream_close(s);
	return 0;
}
