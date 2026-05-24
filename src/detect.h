#ifndef DETECT_H
#define DETECT_H

#include <stdint.h>

#define MAX_DETECTIONS 64

typedef struct {
    float x, y, w, h;
    int class_id;
    float conf;
} DetectBox;

typedef struct {
    DetectBox boxes[MAX_DETECTIONS];
    int count;
    int64_t timestamp_ms;
} DetectResult;

int detect_init(const char *model_path);
int detect_infer(const uint8_t *bgr_img, int w, int h, DetectResult *res);
void detect_deinit();

#endif
