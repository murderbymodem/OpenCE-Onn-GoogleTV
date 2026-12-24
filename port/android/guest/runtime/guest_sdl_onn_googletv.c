/*
GUEST_SDL_ONN_GOOGLETV.C

OpenCE Onn GoogleTV's: the SDL3 functions that the renderer's preload of a
map's GPU programs calls (d3d8_gl.c, program_cache_map_loaded), which the
main project's guest does without, for the 32-bit ARM guest. In the guest
itself, over its C library: nothing of the host's is needed. Weak, so that
the main project's own take their place if guest_sdl.c gets them
(tools/test_onn_googletv_glob.py tests the listing).
*/

#ifdef HALO_ARM32_GUEST

/* before SDL: musl's alloca.h must come first */
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <time.h>
#include <SDL3/SDL.h>

__attribute__((weak)) Uint64 SDL_GetPerformanceFrequency(void)
{
	return 1000000000ULL;
}

__attribute__((weak)) Uint64 SDL_GetPerformanceCounter(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (Uint64)now.tv_sec * 1000000000ULL + (Uint64)now.tv_nsec;
}

/* name against pattern, which has at most one * (any characters) */
static int name_matches(const char *name, const char *pattern)
{
	const char *star = strchr(pattern, '*');
	size_t length = strlen(name), before, after;

	if (!star)
		return !strcmp(name, pattern);
	before = (size_t)(star - pattern);
	after = strlen(star + 1);
	return length >= before + after && !memcmp(name, pattern, before) &&
		!memcmp(name + length - after, star + 1, after);
}

/* SDL's, of a folder's own entries only, for a pattern with at most one *
and no flags; NULL for any other, or a folder that cannot be read. One
allocation, as SDL's: the names' pointers, NULL after the last, then the
names; SDL_free frees it */
__attribute__((weak)) char **SDL_GlobDirectory(const char *path, const char *pattern, SDL_GlobFlags flags, int *count)
{
	DIR *directory;
	struct dirent *entry;
	char *names = NULL, **result;
	size_t used = 0, room = 0, position;
	int found = 0, index;

	if (count)
		*count = 0;
	if (!path || !pattern || flags || strpbrk(pattern, "?/") ||
		(strchr(pattern, '*') && strchr(strchr(pattern, '*') + 1, '*')) || !(directory = opendir(path)))
	{
		return NULL;
	}
	while ((entry = readdir(directory)) != NULL)
	{
		size_t size = strlen(entry->d_name) + 1;

		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") || !name_matches(entry->d_name, pattern))
			continue;
		if (used + size > room)
		{
			char *larger = realloc(names, room = (used + size) * 2);

			if (!larger)
			{
				free(names);
				closedir(directory);
				return NULL;
			}
			names = larger;
		}
		memcpy(names + used, entry->d_name, size);
		used += size;
		found++;
	}
	closedir(directory);
	result = malloc((size_t)(found + 1) * sizeof(*result) + used);
	if (result)
	{
		char *text = (char *)(result + found + 1);

		if (used)
			memcpy(text, names, used);
		for (index = 0, position = 0; index < found; index++)
		{
			result[index] = text + position;
			position += strlen(text + position) + 1;
		}
		result[found] = NULL;
		if (count)
			*count = found;
	}
	free(names);
	return result;
}

#endif
