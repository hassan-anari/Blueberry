/* Layout of the FROZEN fixture header contracts/v1/native/bbf_interop_v1.h, compiled in its own translation unit so
 * test_interop_abi.c can compare it with the public 1.5.0 header (both define the same type names). CR-002 I01. */
#include <stddef.h>
#include "../../contracts/v1/native/bbf_interop_v1.h"
#include "../../contracts/v1/native/bbf_director_view_v1.h"   /* native 1.6.0 candidate fixture */
size_t abi_fx(int what);
size_t abi_fx(int what) {
    switch (what) {
    case 0: return sizeof(bbf_media_v1);
    case 1: return offsetof(bbf_media_v1, probe);
    case 2: return offsetof(bbf_media_v1, open);
    case 3: return offsetof(bbf_media_v1, seek);
    case 4: return offsetof(bbf_media_v1, read_audio);
    case 5: return offsetof(bbf_media_v1, read_video);
    case 6: return offsetof(bbf_media_v1, close);
    case 7: return offsetof(bbf_media_v1, free_mem);
    case 8: return sizeof(bbf_engine_v1);
    case 9: return sizeof(bbf_asr_v1);
    case 10: return offsetof(bbf_asr_v1, transcribe);
    case 11: return sizeof(bbf_pcm_source_v1);
    case 12: return sizeof(bbf_audio_buffer);
    case 13: return sizeof(bbf_video_frame);
    case 14: return sizeof(bbf_audio_format);
    case 15: return BBF_MEDIA_V1_MIN_SIZE;
    case 16: return BBF_ENGINE_V1_MIN_SIZE;
    case 17: return BBF_ASR_V1_MIN_SIZE;
    case 18: return offsetof(bbf_pcm_source_v1, read);
    case 19: return sizeof(bbf_director_view_v1);
    case 20: return offsetof(bbf_director_view_v1, open);
    case 21: return offsetof(bbf_director_view_v1, free_mem);
    case 22: return offsetof(bbf_director_view_v1, frame_info);
    case 23: return BBF_DIRECTOR_VIEW_V1_MIN_SIZE;
    case 24: return BBF_DIRECTOR_VIEW_V1_INFO_SIZE;
    default: return (size_t)-1;
    }
}
