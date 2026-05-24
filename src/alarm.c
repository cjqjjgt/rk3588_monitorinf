#include "alarm.h"
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#define GPIO_LED     79
#define GPIO_BUZZER  80

static int gpio_export(int pin) {
    int fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd < 0) return -1;
    char buf[4]; sprintf(buf, "%d", pin);
    write(fd, buf, strlen(buf));
    close(fd);
    return 0;
}

static int gpio_direction(int pin, const char *dir) {
    char path[64]; sprintf(path, "/sys/class/gpio/gpio%d/direction", pin);
    int fd = open(path, O_WRONLY);
    if (fd < 0) return -1;
    write(fd, dir, strlen(dir));
    close(fd);
    return 0;
}

static int gpio_write(int pin, int value) {
    char path[64]; sprintf(path, "/sys/class/gpio/gpio%d/value", pin);
    int fd = open(path, O_WRONLY);
    if (fd < 0) return -1;
    char c = value ? '1' : '0';
    write(fd, &c, 1);
    close(fd);
    return 0;
}

int alarm_init() {
    gpio_export(GPIO_LED);     usleep(100000);
    gpio_direction(GPIO_LED, "out");
    gpio_export(GPIO_BUZZER);  usleep(100000);
    gpio_direction(GPIO_BUZZER, "out");
    return 0;
}

void alarm_led_on()   { gpio_write(GPIO_LED, 1); }
void alarm_led_off()  { gpio_write(GPIO_LED, 0); }
void alarm_buzzer_on() { gpio_write(GPIO_BUZZER, 1); }
void alarm_buzzer_off(){ gpio_write(GPIO_BUZZER, 0); }