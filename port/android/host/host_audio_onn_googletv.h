/*
HOST_AUDIO_ONN_GOOGLETV.H

OpenCE Onn GoogleTV's change to the thread that mixes the game's sound
(host_sdl.c, audio_thread, which includes this file): in the 32-bit app it
runs at Android's priority for audio. The mix holds the mixer's lock, which
the game's thread takes for every sound call, so a mix put aside for some
other thread keeps the game waiting too; SDL raises only its own audio
thread, which waits for this one. An app may raise its threads as far
(android.os.Process.setThreadPriority does the same); where a system refuses
it the thread stays as it was, and the log says so.
*/

#ifdef __arm__
#include <errno.h>
#include <sys/resource.h>

/* android.os.Process.THREAD_PRIORITY_AUDIO */
#define ONN_GOOGLETV_AUDIO_NICE -16

static void onn_googletv_audio_thread_priority(void)
{
	/* (Linux's setpriority of a thread's number is that thread's alone) */
	if (setpriority(PRIO_PROCESS, (id_t)gettid(), ONN_GOOGLETV_AUDIO_NICE) == 0)
		host_logf(HOST_LOG_INFO, "audio thread %d: priority %d", (int)gettid(), ONN_GOOGLETV_AUDIO_NICE);
	else
		host_logf(HOST_LOG_WARN, "audio thread %d: priority not raised (%s)", (int)gettid(), strerror(errno));
}
#else
#define onn_googletv_audio_thread_priority() ((void)0)
#endif
