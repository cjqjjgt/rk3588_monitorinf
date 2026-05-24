#include "detect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "rknn_api.h"

#define CONF_THRESHOLD 0.3f
#define NMS_THRESHOLD 0.45f

static rknn_context ctx = 0;
static int io_num_output = 0;
static rknn_tensor_attr output_attrs[1];

static float sigmoid(float x) {
    if (x > 5) return 1.0f;
    if (x < -5) return 0.0f;
    return 1.0f / (1.0f + expf(-x));
}

static int cmp(const void *a, const void *b) {
    const DetectBox *da = (const DetectBox*)a;
    const DetectBox *db = (const DetectBox*)b;
    return db->conf > da->conf ? 1 : -1;
}

static float iou(DetectBox a, DetectBox b) {
    float ax1 = a.x - a.w/2, ay1 = a.y - a.h/2;
    float ax2 = a.x + a.w/2, ay2 = a.y + a.h/2;
    float bx1 = b.x - b.w/2, by1 = b.y - b.h/2;
    float bx2 = b.x + b.w/2, by2 = b.y + b.h/2;
    float w = fmax(0, fmin(ax2, bx2) - fmax(ax1, bx1));
    float h = fmax(0, fmin(ay2, by2) - fmax(ay1, by1));
    float inter = w * h;
    return inter / (a.w * a.h + b.w * b.h - inter);
}

int detect_init(const char *model_path) {
    FILE *fp = fopen(model_path, "rb");
    if (!fp) { printf("[INIT] Cannot open model: %s\n", model_path); return -1; }
    fseek(fp, 0, SEEK_END);
    size_t size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *data = (uint8_t*)malloc(size);
    size_t read_len = fread(data, 1, size, fp);
    fclose(fp);
    if (read_len != size) { printf("[INIT] fread size mismatch\n"); free(data); return -1; }

    int ret = rknn_init(&ctx, data, size, 0, NULL);
    free(data);
    if (ret != RKNN_SUCC) { printf("[INIT] rknn_init fail %d\n", ret); return -1; }

    rknn_input_output_num io_num;
    rknn_query(ctx, RKNN_QUERY_IN_OUT_NUM, &io_num, sizeof(io_num));
    io_num_output = io_num.n_output;

    for (int i = 0; i < io_num_output; i++) {
        output_attrs[i].index = i;
        rknn_query(ctx, RKNN_QUERY_OUTPUT_ATTR, &output_attrs[i], sizeof(rknn_tensor_attr));
    }

    printf("[INIT] Model loaded (%d outputs)\n", io_num_output);
    for (int i = 0; i < io_num_output; i++) {
        printf("[INIT] Output[%d] n_dims=%d, dims=[%d,%d,%d,%d], n_elems=%d, type=%d, scale=%.6f\n",
               i, output_attrs[i].n_dims,
               output_attrs[i].dims[0], output_attrs[i].dims[1],
               output_attrs[i].dims[2], output_attrs[i].dims[3],
               output_attrs[i].n_elems, output_attrs[i].type,
               output_attrs[i].scale);
    }
    return 0;
}

int detect_infer(const uint8_t *bgr_img, int w, int h, DetectResult *res) {
    if (!ctx) return -1;
    memset(res, 0, sizeof(DetectResult));

    rknn_input inputs[1] = {{
        .index = 0,
        .type = RKNN_TENSOR_UINT8,
        .size = (uint32_t)(w * h * 3),
        .fmt = RKNN_TENSOR_NHWC,
        .buf = (void*)bgr_img,
    }};
    if (rknn_inputs_set(ctx, 1, inputs) < 0) return -1;
    if (rknn_run(ctx, NULL) < 0) return -1;

    rknn_output outputs[1];
    memset(outputs, 0, sizeof(outputs));
    outputs[0].want_float = 1;
    outputs[0].is_prealloc = 0;
    if (rknn_outputs_get(ctx, 1, outputs, NULL) < 0) return -1;

    float *out = (float*)outputs[0].buf;
    int n_elems = output_attrs[0].n_elems;
    float scale = output_attrs[0].scale;

    static int debug_count = 0;
    if (debug_count < 2) {
        printf("[DEBUG] n_elems=%d, scale=%.6f\n", n_elems, scale);
        printf("[DEBUG] First 16 raw values:\n");
        for (int i = 0; i < 16 && i < n_elems; i++) {
            printf("  [%d]=%.4f", i, out[i]);
            if ((i+1) % 8 == 0) printf("\n");
        }
        debug_count++;
    }

    DetectBox dets[MAX_DETECTIONS];
    int det_count = 0;

    int num_anchors = n_elems / 8;
    const float strides[] = {8, 16, 32};
    const int num_grids[] = {80, 40, 20};
    int grid_idx = 0, grid_y = 0, grid_x = 0;

    for (int a = 0; a < num_anchors && a < 8400; a++) {
        float *pred = out + a * 8;
        
        float tx = pred[0];
        float ty = pred[1];
        float tw = pred[2];
        float th = pred[3];
        float obj = pred[4];
        float c0 = pred[5];
        float c1 = pred[6];
        float c2 = pred[7];

        float obj_s = sigmoid(obj);
        if (obj_s < 0.1) continue;

        float max_cls = fmaxf(fmaxf(sigmoid(c0), sigmoid(c1)), sigmoid(c2));
        float conf = obj_s * max_cls;
        if (conf < CONF_THRESHOLD) continue;

        int cls_id = sigmoid(c0) > sigmoid(c1) ? (sigmoid(c0) > sigmoid(c2) ? 0 : 2) : (sigmoid(c1) > sigmoid(c2) ? 1 : 2);

        float stride = strides[grid_idx];
        float bx = (sigmoid(tx) + grid_x) * stride;
        float by = (sigmoid(ty) + grid_y) * stride;
        float bw = expf(tw) * stride;
        float bh = expf(th) * stride;

        if (bw > 640 || bh > 640 || bw < 10 || bh < 10) continue;

        float cx = bx / 640.0f * w;
        float cy = by / 640.0f * h;
        bw = bw / 640.0f * w;
        bh = bh / 640.0f * h;

        if (det_count < MAX_DETECTIONS) {
            dets[det_count].x = cx;
            dets[det_count].y = cy;
            dets[det_count].w = bw;
            dets[det_count].h = bh;
            dets[det_count].class_id = cls_id;
            dets[det_count].conf = conf;
            det_count++;
        }

        grid_x++;
        if (grid_x >= num_grids[grid_idx]) {
            grid_x = 0;
            grid_y++;
            if (grid_y >= num_grids[grid_idx]) {
                grid_y = 0;
                grid_idx++;
                if (grid_idx >= 3) break;
            }
        }
    }

    qsort(dets, det_count, sizeof(DetectBox), cmp);

    int keep[MAX_DETECTIONS] = {0};
    int keep_count = 0;
    for (int i = 0; i < det_count; i++) {
        int flag = 1;
        for (int j = 0; j < keep_count; j++) {
            if (iou(dets[i], dets[keep[j]]) > NMS_THRESHOLD) {
                flag = 0;
                break;
            }
        }
        if (flag) keep[keep_count++] = i;
    }

    static int print_count = 0;
    if (print_count < 3) {
        printf("[DETECT] %d objects (after NMS):", keep_count);
        for (int i = 0; i < keep_count && i < 10; i++) {
            const char *names[] = {"person", "helmet", "no_helmet", "falling_object"};
            printf(" [%s,conf=%.2f,w=%.0f,h=%.0f]", names[dets[keep[i]].class_id], dets[keep[i]].conf, dets[keep[i]].w, dets[keep[i]].h);
        }
        if (keep_count > 10) printf(" ...+%d more", keep_count - 10);
        printf("\n");
        print_count++;
    }

    for (int i = 0; i < keep_count && i < MAX_DETECTIONS; i++) {
        res->boxes[i] = dets[keep[i]];
    }
    res->count = keep_count;

    rknn_outputs_release(ctx, 1, outputs);
    return 0;
}

void detect_deinit() {
    if (ctx) rknn_destroy(ctx);
}
