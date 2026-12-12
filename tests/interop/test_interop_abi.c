/* Native contract 1.5.0 ABI execution (PH03-CR-002 I01, ACCEPTANCE_MATRIX ABI-01/02/03). Owner: A-CORE.
 * Compiled AND executed on Windows x64 (MinGW UCRT64) and Linux x64: every frozen v1 layout is unchanged (compared with
 * the fixture header compiled in abi_fixture.c), every 1.5.0 addition has the size and offsets printed here, and the
 * size-negotiation macro reads only covered members. Marker: interop_abi=checked ... */
#include "bbf/bbf_interop.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_contract.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

size_t abi_fx(int what);

int main(void) {
    bbf_media_v1 media;
    bbf_host_api api;
    size_t p = sizeof(void *);
    /* ABI-01: frozen v1 prefix byte-identical */
    CHECK(abi_fx(0) == BBF_MEDIA_V1_MIN_SIZE && BBF_MEDIA_V1_MIN_SIZE == abi_fx(15));
    CHECK(abi_fx(1) == offsetof(bbf_media_v1, probe) && abi_fx(2) == offsetof(bbf_media_v1, open) && abi_fx(3) == offsetof(bbf_media_v1, seek));
    CHECK(abi_fx(4) == offsetof(bbf_media_v1, read_audio) && abi_fx(5) == offsetof(bbf_media_v1, read_video));
    CHECK(abi_fx(6) == offsetof(bbf_media_v1, close) && abi_fx(7) == offsetof(bbf_media_v1, free_mem));
    CHECK(abi_fx(8) == sizeof(bbf_engine_v1) && abi_fx(9) == sizeof(bbf_asr_v1) && abi_fx(10) == offsetof(bbf_asr_v1, transcribe));
    CHECK(abi_fx(11) == sizeof(bbf_pcm_source_v1) && abi_fx(18) == offsetof(bbf_pcm_source_v1, read));
    CHECK(abi_fx(12) == sizeof(bbf_audio_buffer) && abi_fx(13) == sizeof(bbf_video_frame) && abi_fx(14) == sizeof(bbf_audio_format));
    CHECK(abi_fx(16) == BBF_ENGINE_V1_MIN_SIZE && abi_fx(17) == BBF_ASR_V1_MIN_SIZE);
    CHECK(BBF_INTEROP_ABI == 1 && BBF_INTEROP_MINOR == 1 && BBF_MODULE_ABI == 1 && BBF_CORE_API_VERSION == 1);
    CHECK(BBF_HOST_API_V1_SIZE == offsetof(bbf_host_api, module_ctx));
    CHECK(BBF_TRUST_GATE_V1_4_SIZE == offsetof(bbf_trust_gate, lease_runtime));
    if (p == 8) {
        /* x64 values: frozen */
        CHECK_EQ_INT((int)BBF_MEDIA_V1_MIN_SIZE, 64);
        CHECK_EQ_INT((int)BBF_ENGINE_V1_MIN_SIZE, 32);
        CHECK_EQ_INT((int)BBF_ASR_V1_MIN_SIZE, 40);
        CHECK_EQ_INT((int)BBF_HOST_API_V1_SIZE, 56);
        CHECK_EQ_INT((int)BBF_TRUST_GATE_V1_SIZE, 32);
        CHECK_EQ_INT((int)BBF_TRUST_GATE_V1_4_SIZE, 56);
        /* ABI-02: 1.5.0 additions (executed values; CONTRACT_DELTA records them) */
        CHECK_EQ_INT((int)offsetof(bbf_media_v1, cancel), 64);
        CHECK_EQ_INT((int)BBF_MEDIA_V1_1_SIZE, 72);
        CHECK_EQ_INT((int)sizeof(bbf_host_api), 72);
        CHECK_EQ_INT((int)offsetof(bbf_host_api, module_ctx), 56);
        CHECK_EQ_INT((int)offsetof(bbf_host_api, services), 64);
        CHECK_EQ_INT((int)BBF_HOST_API_V1_1_SIZE, 72);
        CHECK_EQ_INT((int)offsetof(bbf_host_services_v1, host_free), 8);
        CHECK_EQ_INT((int)offsetof(bbf_host_services_v1, asset_acquire), 16);
        CHECK_EQ_INT((int)offsetof(bbf_host_services_v1, asset_list), 56);
        CHECK_EQ_INT((int)offsetof(bbf_host_services_v1, runtime_acquire), 64);
        CHECK_EQ_INT((int)offsetof(bbf_host_services_v1, runtime_release), 88);
        CHECK_EQ_INT((int)BBF_HOST_SERVICES_V1_SIZE, 96);
        CHECK_EQ_INT((int)offsetof(bbf_trust_gate, lease_runtime), 56);
        CHECK_EQ_INT((int)offsetof(bbf_trust_gate, lease_release), 104);
        CHECK_EQ_INT((int)BBF_TRUST_GATE_V1_5_SIZE, 112);
        CHECK_EQ_INT((int)sizeof(bbf_asset_ref), 56);
        CHECK_EQ_INT((int)sizeof(bbf_asset_info), 48);
        CHECK_EQ_INT((int)sizeof(bbf_asset_view), 96);
        CHECK_EQ_INT((int)sizeof(bbf_runtime_info), 40);
        CHECK_EQ_INT((int)sizeof(bbf_engine_call), 56);
    }
    /* DV-ABI (native 1.6.0 candidate): director_view@1 public block == frozen fixture; base ends at free_mem, A1 at frame_info */
    CHECK(abi_fx(19) == sizeof(bbf_director_view_v1) && abi_fx(20) == offsetof(bbf_director_view_v1, open));
    CHECK(abi_fx(21) == offsetof(bbf_director_view_v1, free_mem) && abi_fx(22) == offsetof(bbf_director_view_v1, frame_info));
    CHECK(abi_fx(23) == BBF_DIRECTOR_VIEW_V1_MIN_SIZE && abi_fx(24) == BBF_DIRECTOR_VIEW_V1_INFO_SIZE);
    CHECK(BBF_DIRECTOR_VIEW_V1_MIN_SIZE == offsetof(bbf_director_view_v1, free_mem) + sizeof(void (*)(void)));
    CHECK(BBF_DIRECTOR_VIEW_V1_INFO_SIZE == offsetof(bbf_director_view_v1, frame_info) + sizeof(void (*)(void)));
    CHECK(BBF_DIRECTOR_VIEW_V1_INFO_SIZE == sizeof(bbf_director_view_v1));
    if (p == 8) {
        CHECK_EQ_INT((int)BBF_DIRECTOR_VIEW_V1_MIN_SIZE, 64);
        CHECK_EQ_INT((int)BBF_DIRECTOR_VIEW_V1_INFO_SIZE, 72);
    }
    {
        bbf_director_view_v1 dv;
        memset(&dv, 0, sizeof dv);
        dv.size = BBF_DIRECTOR_VIEW_V1_MIN_SIZE;
        CHECK(!BBF_TABLE_HAS(&dv, bbf_director_view_v1, frame_info) && BBF_TABLE_HAS(&dv, bbf_director_view_v1, free_mem));
        dv.size = BBF_DIRECTOR_VIEW_V1_INFO_SIZE;
        CHECK(BBF_TABLE_HAS(&dv, bbf_director_view_v1, frame_info));
    }
    printf("director_view_abi=checked base=%u a1=%u\n", (unsigned)BBF_DIRECTOR_VIEW_V1_MIN_SIZE, (unsigned)BBF_DIRECTOR_VIEW_V1_INFO_SIZE);
    /* ABI-03: BBF_TABLE_HAS reads only covered members */
    memset(&media, 0, sizeof media);
    media.size = (uint32_t)BBF_MEDIA_V1_MIN_SIZE;
    CHECK(!BBF_TABLE_HAS(&media, bbf_media_v1, cancel) && BBF_TABLE_HAS(&media, bbf_media_v1, free_mem));
    media.size = (uint32_t)BBF_MEDIA_V1_1_SIZE - 1;
    CHECK(!BBF_TABLE_HAS(&media, bbf_media_v1, cancel));
    media.size = (uint32_t)BBF_MEDIA_V1_1_SIZE;
    CHECK(BBF_TABLE_HAS(&media, bbf_media_v1, cancel));
    CHECK(!BBF_TABLE_HAS((bbf_media_v1 *)NULL, bbf_media_v1, cancel));
    memset(&api, 0, sizeof api);
    api.size = (uint32_t)BBF_HOST_API_V1_SIZE;
    CHECK(!BBF_TABLE_HAS(&api, bbf_host_api, module_ctx) && !BBF_TABLE_HAS(&api, bbf_host_api, services));
    api.size = (uint32_t)BBF_HOST_API_V1_1_SIZE;
    CHECK(BBF_TABLE_HAS(&api, bbf_host_api, services));
    printf("interop_abi=checked pointer_bits=%u platform=%s media_v1=%u media_v1_1=%u engine_v1=%u asr_v1=%u host_api_v1=%u host_api=%u "
           "services_v1=%u trust_gate_v1=%u trust_gate_v1_4=%u trust_gate_v1_5=%u asset_ref=%u asset_info=%u asset_view=%u runtime_info=%u engine_call=%u\n",
           (unsigned)(p * 8),
#if defined(_WIN32)
           "windows",
#else
           "linux",
#endif
           (unsigned)BBF_MEDIA_V1_MIN_SIZE, (unsigned)BBF_MEDIA_V1_1_SIZE, (unsigned)BBF_ENGINE_V1_MIN_SIZE, (unsigned)BBF_ASR_V1_MIN_SIZE,
           (unsigned)BBF_HOST_API_V1_SIZE, (unsigned)sizeof(bbf_host_api), (unsigned)BBF_HOST_SERVICES_V1_SIZE, (unsigned)BBF_TRUST_GATE_V1_SIZE,
           (unsigned)BBF_TRUST_GATE_V1_4_SIZE, (unsigned)BBF_TRUST_GATE_V1_5_SIZE, (unsigned)sizeof(bbf_asset_ref), (unsigned)sizeof(bbf_asset_info),
           (unsigned)sizeof(bbf_asset_view), (unsigned)sizeof(bbf_runtime_info), (unsigned)sizeof(bbf_engine_call));
    return CHECK_DONE("interop_abi");
}
