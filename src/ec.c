// ec - echo canceller

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <speex/speex_echo.h>

#include "audio.h"
#include "conf.h"
#include "util.h"

const char *usage =
    "Usage:\n %s -c {input channels} -l {loopback channel} -m {mic channel list} [options]\n"
    "Options:\n"
    " -i PCM            capture PCM (default)\n"
    " -r rate           sample rate (16000)\n"
    " -c channels       capture channels\n"
    " -b size           buffer size (262144)\n"
    " -f filter_length  AEC filter length (2048)\n"
    " -l loopback       loopback channel\n"
    " -m mic_channels   microphone channel list\n"
    " -s                save audio to /tmp/recording.raw and /tmp/out.raw\n"
    " -D                daemonize\n"
    " -h                display this help text\n"

    " -o PCM            playback PCM (default)\n"
    " -p channels       playback channels (1)\n"
    " -d delay          system delay in ms between playback and capture (0)\n"
    " -F frame_len_ms   frame length in ms (10)\n"

    "Note:\n"
    " Echo Cancellation with loopback channel\n"
    "  `cat /tmp/ec.output > out.raw` to get recording audio\n"
    " Only support mono playback\n"

    "Note:\n"
    " Access audio I/O through named pipes (/tmp/ec.input for playback and /tmp/ec.output for recording)\n"
    "  `cat audio.raw > /tmp/ec.input` to play audio\n"
    "  `cat /tmp/ec.output > out.raw` to get recording audio\n"
    " Only support mono playback\n";

volatile sig_atomic_t g_is_quit = 0;

extern int fifo_setup(conf_t *conf);
extern int fifo_write(void *buf, size_t frames);

void int_handler(int signal)
{
    g_is_quit = signal;
}

void daemonize(void)
{
    pid_t pid, sid;

    /* Fork off the parent process */
    pid = fork();
    if (pid < 0)
    {
        printf("fork() failed\n");
        exit(EXIT_FAILURE);
    }
    /* If we got a good PID, then
        we can exit the parent process. */
    if (pid > 0)
    {
        exit(EXIT_SUCCESS);
    }

    /* Change the file mode mask */
    umask(0);

    /* Open any logs here */

    /* Create a new SID for the child process */
    sid = setsid();
    if (sid < 0)
    {
        printf("setsid() failed\n");
        exit(EXIT_FAILURE);
    }

    /* Change the current working directory */
    if ((chdir("/")) < 0)
    {
        printf("chdir() failed\n");
        exit(EXIT_FAILURE);
    }
}


int main(int argc, char *argv[])
{
    SpeexEchoState *echo_state;
    int16_t *rec = NULL;
    int16_t *near = NULL;
    int16_t *far = NULL;
    int16_t *out = NULL;
    FILE *fp_rec = NULL;
    FILE *fp_far = NULL;
    FILE *fp_out = NULL;

    int opt = 0;
    int delay = 0;
    int save_audio = 0;
    int daemon = 0;
    int frame_len_ms = 10;
    int filter_len_ms = 256;
    char *mic_list_str = NULL;
    int mic_list[32];
    int loopback_channel = -1;

    conf_t config = {
        .rec_pcm = "default",
        .out_pcm = "default",
        .playback_fifo = "/tmp/ec.input",
        .out_fifo = "/tmp/ec.output",
        .rate = 16000,
        .rec_channels = 0,
        .ref_channels = 1,
        .out_channels = 0,
        .bits_per_sample = 16,
        .buffer_size = 1024 * 16,
        .playback_fifo_size = 1024 * 4,
        .filter_length = 4096,
        .bypass = 0
    };

    while ((opt = getopt(argc, argv, "b:c:p:d:Df:F:hi:l:m:o:r:s")) != -1)
    {
        switch (opt)
        {
        case 'b':
            config.buffer_size = atoi(optarg);
            break;
        case 'c':
            config.rec_channels = atoi(optarg);
            config.out_channels = config.rec_channels;
            break;
        case 'p':
            config.ref_channels = atoi(optarg);
            break;
        case 'd':
            delay = atoi(optarg);
            break;
        case 'D':
            daemon = 1;
            break;
        case 'f':
            filter_len_ms = atoi(optarg);
            break;
        case 'F':
            frame_len_ms = atoi(optarg);
            break;
        case 'h':
            printf(usage, argv[0]);
            exit(EXIT_SUCCESS);
        case 'i':
            config.rec_pcm = optarg;
            break;
        case 'l':
            loopback_channel = atoi(optarg);
            // loopback channel
            break;
        case 'o':
            config.out_pcm = optarg;
            break;
        case 'm':
            // microphone channel list
            mic_list_str = optarg;
            break;
        case 'r':
            config.rate = atoi(optarg);
            break;
        case 's':
            save_audio = 1;
            break;
        case '?':
            printf("\n");
            printf(usage, argv[0]);
            exit(EXIT_FAILURE);
        default:
            break;
        }
    }

    if (loopback_channel > 0) {
        if (config.rec_channels <= 0) {
            printf("Capture channels is not set, use '-c' to set one\n");
            exit(EXIT_FAILURE);
        }
        if (loopback_channel >= (int)config.rec_channels) {
            printf("The loopback channel %d is not valid\n", loopback_channel);
            exit(EXIT_FAILURE);
        }
        char *mic_channel_str = strtok(mic_list_str, ",");
        config.out_channels = 0;
        while (mic_channel_str != NULL) {
            unsigned channel = atoi(mic_channel_str);
            if (channel >= config.rec_channels) {
                printf("The channel number %d must be less than input channels %d\n", channel, config.rec_channels);
                exit(EXIT_FAILURE);
            }

            mic_list[config.out_channels] = channel;
            config.out_channels++;

            if (config.out_channels >= config.rec_channels) {
                printf("The output channels %d must be less than input channels %d\n", config.out_channels, config.rec_channels);
                exit(EXIT_FAILURE);
            }

            mic_channel_str = strtok(NULL, ",");
        }
	}
	else {
        if (config.rec_channels == 0)
	        config.rec_channels = 2;
        if (config.out_channels == 0)
	        config.out_channels = 2;
		config.bypass = 1;
	}

    if (daemon) {
        daemonize();
    }

    int frame_size = power2(config.rate * frame_len_ms / 1000); // ms
    config.filter_length = config.rate * filter_len_ms / 1000;  // ms

    if (save_audio) {
        fp_rec = fopen("/tmp/recording.raw", "wb");
        fp_out = fopen("/tmp/out.raw", "wb");
        if (loopback_channel < 0)
            fp_far = fopen("/tmp/playback.raw", "wb");

        if (fp_rec == NULL || fp_out == NULL ||
                    (loopback_channel < 0 && fp_far == NULL))
        {
            printf("Fail to open file(s)\n");
            exit(EXIT_FAILURE);
        }
    }

    rec = (int16_t *)calloc(frame_size * config.rec_channels, sizeof(int16_t));
    far = (int16_t *)calloc(frame_size * config.ref_channels, sizeof(int16_t));
    out = (int16_t *)calloc(frame_size * config.out_channels, sizeof(int16_t));
    if (loopback_channel >= 0)
        near = (int16_t *)calloc(frame_size * config.out_channels, sizeof(int16_t));

    if (rec == NULL || far == NULL || out == NULL ||
            (loopback_channel >= 0  && near == NULL))
    {
        printf("Fail to allocate memory\n");
        exit(EXIT_FAILURE);
    }

    // Configures signal handling.
    struct sigaction sig_int_handler;
    sig_int_handler.sa_handler = int_handler;
    sigemptyset(&sig_int_handler.sa_mask);
    sig_int_handler.sa_flags = 0;
    sigaction(SIGINT, &sig_int_handler, NULL);
    sig_int_handler.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &sig_int_handler, NULL);

    echo_state = speex_echo_state_init_mc(frame_size,
                                          config.filter_length,
                                          config.out_channels,
                                          config.ref_channels);
    speex_echo_ctl(echo_state, SPEEX_ECHO_SET_SAMPLING_RATE, &(config.rate));

	if (loopback_channel < 0)
	    playback_start(&config);
    capture_start(&config);
    fifo_setup(&config);

    printf("Running... Press Ctrl+C to exit\n");

    int timeout = 200 * 1000 * frame_size / config.rate;    // ms

    // system delay between recording and playback
    if (loopback_channel < 0) {
        int delay_frames = config.rate * delay / 1000; // ms
        printf("skip frames %d\n", capture_skip(delay_frames));
    }

    while (!g_is_quit)
    {
        capture_read(rec, frame_size, timeout);
        if (loopback_channel < 0)
            playback_read(far, frame_size, timeout);

        if (config.bypass)
            memcpy(out, rec, frame_size * config.rec_channels * config.bits_per_sample / 8);
        else if (loopback_channel < 0)
            speex_echo_cancellation(echo_state, rec, far, out);
        else
        {
            for (int i=0; i<frame_size; i++) {
                for (unsigned mic=0; mic<config.out_channels; mic++) {
                    int channel = mic_list[mic];
                    near[config.out_channels * i + channel] = rec[config.rec_channels * i + channel];
                }
                far[i] = rec[config.rec_channels * i + loopback_channel];
            }
            speex_echo_cancellation(echo_state, near, far, out);
        }

        if (fp_rec)
        {
            fwrite(rec, 2, frame_size * config.rec_channels, fp_rec);
            fwrite(out, 2, frame_size * config.out_channels, fp_out);
            if (loopback_channel < 0)
                fwrite(far, 2, frame_size * config.ref_channels, fp_far);
        }

        fifo_write(out, frame_size);
    }

    printf("Caught signal %d, quit...\n", g_is_quit);

    if (fp_rec)
    {
        fclose(fp_rec);
        fclose(fp_out);
    }
    if (fp_far)
        fclose(fp_far);

    free(rec);
    free(near);
    free(far);
    free(out);

    capture_stop();
    if (loopback_channel < 0)
        playback_stop();

    return EXIT_SUCCESS;
}
