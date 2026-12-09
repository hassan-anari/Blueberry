/* Cross-module capability contracts (version 1). Each table is versioned independently of the module ABI.
 * A consumer obtains a table through bbf_registry_require() (host) or bbf_host_api.require() (module). */
#ifndef BBF_CAPS_H
#define BBF_CAPS_H
#include "bbf_module.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- media.probe@1 / media.audio@1 / media.frame@1
 * Provided by the media module (minimal FFmpeg, PR #4). All functions are re-entrant; probe/extract may run on
 * any job thread. Results returned as UTF-8 JSON are freed with free_mem. */
#define BBF_CAP_MEDIA "media@1"
typedef struct bbf_media_v1 {
    uint32_t abi, size;
    /* JSON media description (container, duration_us, video/audio stream facts) */
    int (*probe_json)(bbf_module_inst *m, const char *path, char **json_out, char *err, size_t el);
    /* decode all audio to mono 16-bit PCM WAV at `rate` Hz, written atomically to dst (shared by ASR + subtitles) */
    int (*extract_audio_wav)(bbf_module_inst *m, const char *src, const char *dst, int rate, const bbf_progress *p, char *err, size_t el);
    /* peak envelope, `count` buckets in 0..1 */
    int (*waveform)(bbf_module_inst *m, const char *src, float *peaks, int count, const bbf_progress *p, char *err, size_t el);
    /* RGBA frame displayed at t_us, fitted into max_w x max_h; *rgba freed with free_mem */
    int (*frame_rgba)(bbf_module_inst *m, const char *src, int64_t t_us, int max_w, int max_h,
                      uint8_t **rgba, int *w, int *h, char *err, size_t el);
    const char *(*ffmpeg_version)(bbf_module_inst *m);
    void (*free_mem)(void *p);
    /* --- appended in 1.1 (callers check size) --- local export: H.264/AAC MP4 with an optional ASS overlay */
    int (*export_mp4)(bbf_module_inst *m, const char *src, const char *dst, const char *ass_path, const char *fonts_dir,
                      int out_w, int out_h, const bbf_progress *p, char *err, size_t el);
} bbf_media_v1;

/* ---------------------------------------------------------------- asr.transcribe@1
 * Provided by the ASR module (tinyasr runtime + model packs, PR #7). transcribe() is synchronous and is meant to
 * run on a host job; it honours progress->cancel. The result is caption-ready JSON:
 *   {"engine":..,"package_id":..,"package_version":..,"word_ts":"native|none|..","audio_s":..,"infer_s":..,
 *    "segments":[{"start_us":..,"end_us":..,"text":..,"words":[{"start_us":..,"end_us":..,"text":..}]}]} */
#define BBF_CAP_ASR "asr@1"
typedef struct bbf_asr_v1 {
    uint32_t abi, size;
    /* engine_dir: installed engine package directory; model_dir: installed model package directory */
    int (*load_model)(bbf_module_inst *m, const char *engine_dir, const char *model_dir, char *err, size_t el);
    void (*unload_model)(bbf_module_inst *m);
    int (*model_loaded)(bbf_module_inst *m);
    /* media_path: any audio/video; non-WAV input is converted through the media capability (shared FFmpeg) */
    int (*transcribe)(bbf_module_inst *m, const char *media_path, const char *language, int beam, int threads,
                      const bbf_progress *p, char **json_out, char *err, size_t el);
    const char *(*engine_info)(bbf_module_inst *m);  /* JSON */
    void (*free_mem)(void *p);
} bbf_asr_v1;

/* ---------------------------------------------------------------- director.scene@1
 * Provided by the Director 3D module (PR #6 engine, unchanged). Scene handles are module-owned and freed with
 * scene_close; render buffers with free_mem. All calls on the main/UI thread except render_shot_rgba, which is
 * re-entrant per scene handle. */
#define BBF_CAP_DIRECTOR "director.scene@1"
typedef struct bbf_director_scene bbf_director_scene;
typedef struct bbf_director_v1 {
    uint32_t abi, size;
    bbf_director_scene *(*scene_open)(bbf_module_inst *m, const char *path, char *err, size_t el);
    int (*scene_save)(bbf_module_inst *m, bbf_director_scene *s, const char *path, char *err, size_t el);
    void (*scene_close)(bbf_module_inst *m, bbf_director_scene *s);
    /* JSON summary: id, title, shots[], actors[], counts, hash */
    char *(*scene_summary_json)(bbf_module_inst *m, bbf_director_scene *s);
    int (*render_shot_rgba)(bbf_module_inst *m, bbf_director_scene *s, int shot, float t, int long_px,
                            uint8_t **rgba, int *w, int *h, char *err, size_t el);
    /* move actor `index` by dx,dy metres (an edit that the scene's revision/hash reflects) */
    int (*move_actor)(bbf_module_inst *m, bbf_director_scene *s, int index, float dx, float dy);
    uint64_t (*scene_hash)(bbf_module_inst *m, bbf_director_scene *s);
    const char *(*build_info)(bbf_module_inst *m);
    void (*free_mem)(void *p);
} bbf_director_v1;


/* ---------------------------------------------------------------- subtitle.template@1
 * Provided by the built-in template module (logical module inside the core, no DLL: template packages are data-only).
 * It installs nothing itself; it reads installed `subtitle-template` packages, resolves their font/asset
 * dependencies, and produces a *static fixture preview* (ASS through the PR #4 writer). The advanced subtitle
 * renderer is developed independently and plugs in through the renderer capability declared by the package
 * (renderer.requires); this module never claims to render advanced templates. */
#define BBF_CAP_TEMPLATE "subtitle.template@1"
typedef struct bbf_template_v1 {
    uint32_t abi, size;
    /* JSON array of installed templates [{id,version,title_en,title_fa,renderer,fonts[],preview}] */
    char *(*list_json)(bbf_module_inst *m);
    /* resolve an exact version (pinned) or the active one (version NULL); writes the template's JSON descriptor.
     * Returns BBF_E_NOT_FOUND (-3) when the pinned version is not installed. */
    int (*resolve)(bbf_module_inst *m, const char *id, const char *version, char **json_out, char *dir, size_t dcap, char *err, size_t el);
    /* caption document (JSON, words with start_us/end_us) -> ASS file using the template's static style mapping */
    int (*write_ass)(bbf_module_inst *m, const char *template_json, const char *caption_doc_json, int canvas_w, int canvas_h,
                     const char *ass_path, char *err, size_t el);
    /* renderer negotiation: 1 if the template's required renderer capability is available in this installation */
    int (*renderer_available)(bbf_module_inst *m, const char *template_json, char *why, size_t wcap);
    void (*free_mem)(void *p);
} bbf_template_v1;

#ifdef __cplusplus
}
#endif
#endif
