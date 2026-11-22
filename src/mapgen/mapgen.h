/* Surface-detail maps made from the player's own game files (research 53, 55).
 *
 * Plain C, no Windows, no Direct3D, no game memory: it reads the texture archive from
 * disk and writes one small picture per texture. The DLL calls it once (module vkr);
 * the same file builds on the host as a test tool (-DMAPGEN_HOST).
 *
 * It follows tools/detailmaps.py without the hand corrections: for every texture with a
 * night twin (<name>_ni) the pair tells which pixels are window glass. */
#ifndef MAPGEN_H
#define MAPGEN_H

#define MAPGEN_VERSION 1 /* raise when the maps would come out differently: the kept ones are made again */

typedef void (*mapgen_log_fn)(const char *text);

typedef struct {
    int pairs;    /* textures with a night twin */
    int made;     /* maps written */
    int no_glass; /* pairs in which no glass was found */
    int skipped;  /* pairs not understood (unknown kind, sizes that do not fit, damaged data) */
} mapgen_result;

/* 1 if out_dir holds maps made by this version from an archive of this size. */
int mapgen_fresh(const char *archive, const char *out_dir, char sep);
/* Make the maps: <out_dir><sep><name>.pam, and the note that says they are complete.
 * out_dir must exist. Returns 0 if the archive could not be read at all. Never trusts
 * the file: whatever does not fit is skipped. */
int mapgen_run(const char *archive, const char *out_dir, char sep, mapgen_log_fn log, mapgen_result *result);

#endif
