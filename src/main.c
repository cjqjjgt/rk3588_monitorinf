#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#include <sys/sysinfo.h>
#include "ffmpeg_getframe.h"
#include "mpp_decoder.h"
#include "mpp_encoder.h"
#include "queue.h"
#include "rga_convert.h"
#include "detect.h"
#include "event_manager.h"
#include "mp4_recorder.h"

static volatile int running = 1;
void sig_handler(int sig) { running = 0; }

typedef struct { CircularQueue *pkt_q; FFmpegContext *ff; } CaptureParams;
typedef struct { MppDecoder *dec; MppEncoder *enc; CircularQueue *pkt_q; FILE *raw_file; uint8_t *bgr_buf; int codec_id, width, height, fps; } ProcessParams;

void *capture_thread(void *arg) {
    CaptureParams *p = (CaptureParams*)arg;
    while (running) {
        AVPacket *pkt = ffmpeg_get_packet(p->ff);
        if (!pkt) { usleep(1000); continue; }
        AVPacket *new_pkt = av_packet_alloc();
        av_packet_ref(new_pkt, pkt);
        ffmpeg_packet_unref(p->ff);
        while (running && !queue_push(p->pkt_q, new_pkt)) usleep(2000);
    }
    ffmpeg_context_destroy(p->ff);
    return NULL;
}

void *process_thread(void *arg) {
    ProcessParams *p = (ProcessParams*)arg;
    int frame_cnt = 0;
    int silence_frames = 0;
    int extradata_obtained = 0;
    int prefill_frames = 25 * 40;

    while (running) {
        AVPacket *pkt = NULL;
        if (!queue_pop(p->pkt_q, (void**)&pkt)) { usleep(5000); continue; }

        if (!mpp_decoder_packet_init(p->dec, pkt)) { av_packet_free(&pkt); continue; }
        if (!mpp_decoder_decode(p->dec)) {
            mpp_decoder_frame_deinit(p->dec);
            mpp_packet_deinit(&p->dec->dec_packet);
            av_packet_free(&pkt);
            continue;
        }
        MppFrame frame = p->dec->dec_frame;
        if (!frame) { mpp_packet_deinit(&p->dec->dec_packet); av_packet_free(&pkt); continue; }

        if (prefill_frames > 0) {
            prefill_frames--;
        } else {
            if (silence_frames > 0) {
                silence_frames--;
            } else if (frame_cnt % 5 == 0 && !event_is_recording()) {
                if (rga_convert_nv12_to_bgr(frame, 640, 640, p->bgr_buf) == 0) {
                    DetectResult res;
                    if (detect_infer(p->bgr_buf, 640, 640, &res) == 0) {
                        int falling = 0, no_helmet = 0;
                        for (int i = 0; i < res.count; i++) {
                            if (res.boxes[i].class_id == 3 && res.boxes[i].conf > 0.7) {
                                falling = 1;
                                printf("[DETECT] Falling object: conf=%.2f\n", res.boxes[i].conf);
                            }
                            if (res.boxes[i].class_id == 2 && res.boxes[i].conf > 0.7) {
                                no_helmet = 1;
                                printf("[DETECT] No helmet: conf=%.2f\n", res.boxes[i].conf);
                            }
                        }
                        if (falling || no_helmet) {
                            EventType t = falling ? EVENT_FALLING : EVENT_NO_HELMET;
                            printf("[EVENT] %s detected\n", falling ? "Falling object" : "No helmet");
                            event_manager_report_falling(t, mpp_frame_get_pts(frame));
                            silence_frames = 90 * 25;
                        }
                    }
                }
            }
        }

        if (mpp_encoder_encode(p->enc, frame)) {
            void *ptr = mpp_packet_get_pos(p->enc->enc_packet);
            size_t len = mpp_packet_get_length(p->enc->enc_packet);
            int64_t pts = mpp_packet_get_pts(p->enc->enc_packet);
            event_manager_feed_packet((uint8_t*)ptr, len, pts);
            fwrite(ptr, 1, len, p->raw_file); fflush(p->raw_file);
            if (event_is_recording()) event_write_packet((uint8_t*)ptr, len);
            event_manager_tick();

            if (!extradata_obtained && frame_cnt < 5) {
                uint8_t *ext = NULL; size_t ext_sz = 0;
                if (mpp_encoder_get_extradata(p->enc, &ext, &ext_sz) == 0 && ext_sz > 0) {
                    event_manager_set_codec_info(p->codec_id, p->width, p->height, p->fps, ext, ext_sz);
                    free(ext);
                    extradata_obtained = 1;
                }
            }
            mpp_packet_deinit(&p->enc->enc_packet);
        }

        mpp_frame_deinit(&frame);
        mpp_packet_deinit(&p->dec->dec_packet);
        av_packet_free(&pkt);
        frame_cnt++;
        if (frame_cnt % 30 == 0) {
            printf("Encoded %d frames", frame_cnt);
            if (prefill_frames > 0) printf(" (prefilling, %d left)", prefill_frames);
            printf("\n");
        }

        if (frame_cnt % 30 == 0 && !event_is_recording()) {
            struct sysinfo info;
            if (sysinfo(&info) == 0) {
                unsigned long total = info.totalram * info.mem_unit;
                unsigned long free = info.freeram * info.mem_unit;
                if ((int)((total - free) * 100 / total) > 80) {
                    event_manager_trim();
                    printf("Memory trimmed\n");
                }
            }
        }
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) { printf("Usage: %s <rtsp_or_dev>\n", argv[0]); return 1; }
    signal(SIGINT, sig_handler);
    event_manager_init((EventConfig){30, 30});

    FFmpegContext *ff = ffmpeg_context_create(argv[1]);
    if (!ffmpeg_init(ff)) return 1;
    MppCodingType codec_type = (ffmpeg_get_codec_id(ff) == AV_CODEC_ID_HEVC) ?
                                MPP_VIDEO_CodingHEVC : MPP_VIDEO_CodingAVC;
    int av_codec_id = (codec_type == MPP_VIDEO_CodingHEVC) ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;

    MppDecoder *dec = mpp_decoder_create(codec_type); mpp_decoder_init(dec);
    AVPacket *first = NULL;
    for (int i = 0; i < 100; i++) {
        first = ffmpeg_get_packet(ff);
        if (!first) { usleep(10000); continue; }
        if (first->flags & AV_PKT_FLAG_KEY) break;
        av_packet_unref(first); first = NULL;
    }
    if (!first || !mpp_decoder_group_init(dec, first)) return 1;
    ffmpeg_packet_unref(ff);

    MppEncoder *enc = mpp_encoder_create(mpp_decoder_get_hor(dec), mpp_decoder_get_ver(dec),
                                         mpp_decoder_get_width(dec), mpp_decoder_get_height(dec),
                                         25, 25, codec_type);
    mpp_encoder_init(enc);

    event_manager_set_codec_info(av_codec_id, mpp_decoder_get_width(dec), mpp_decoder_get_height(dec), 25, NULL, 0);

    if (detect_init("model/helmet_falling.rknn") != 0) return 1;

    CircularQueue pkt_q; queue_init(&pkt_q);
    FILE *raw_file = fopen("output_raw.h264", "wb");
    uint8_t *bgr_buf = (uint8_t*)malloc(640 * 640 * 3);
    CaptureParams cap_p = { &pkt_q, ff };
    ProcessParams proc_p = { dec, enc, &pkt_q, raw_file, bgr_buf, av_codec_id,
                             mpp_decoder_get_width(dec), mpp_decoder_get_height(dec), 25 };

    pthread_t tid_cap, tid_proc;
    pthread_create(&tid_cap, NULL, capture_thread, &cap_p);
    pthread_create(&tid_proc, NULL, process_thread, &proc_p);
    printf("System started with 40s prefill. Press Ctrl+C to stop.\n");
    while (running) sleep(1);

    pthread_join(tid_cap, NULL); pthread_join(tid_proc, NULL);
    queue_destroy(&pkt_q); free(bgr_buf); fclose(raw_file);
    mpp_decoder_destroy(dec); mpp_encoder_destroy(enc); detect_deinit();
    printf("Clean exit.\n");
    return 0;
}
