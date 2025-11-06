/*
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "esp_log.h"
#include "driver/rmt_tx.h"
#include "led_strip_encoder.h"
#include "driver/gpio.h"

#define RMT_LED_STRIP_RESOLUTION_HZ 10000000 // 10MHz resolution, 1 tick = 0.1us (led strip needs a high resolution)
#define RMT_LED_STRIP_GPIO_NUM      3

#define EXAMPLE_LED_NUMBERS         61
#define EXAMPLE_CHASE_SPEED_MS      1000

#define BUTTON_INPUT_GPIO           GPIO_NUM_2

static const char *TAG = "example";


TimerHandle_t debounce_timer;

static const int WAIT_CYCLE_MS = 10;

static int mode = 0;
static const int mode_count = 6;

static uint8_t led_strip_pixels[EXAMPLE_LED_NUMBERS * 3];

/**
 * @brief Simple helper function, converting HSV color space to RGB color space
 *
 * Wiki: https://en.wikipedia.org/wiki/HSL_and_HSV
 *
 */
void led_strip_hsv2rgb(uint32_t h, uint32_t s, uint32_t v, uint32_t *r, uint32_t *g, uint32_t *b)
{
    h %= 360; // h -> [0,360]
    uint32_t rgb_max = v * 2.55f;
    uint32_t rgb_min = rgb_max * (100 - s) / 100.0f;

    uint32_t i = h / 60;
    uint32_t diff = h % 60;

    // RGB adjustment amount by hue
    uint32_t rgb_adj = (rgb_max - rgb_min) * diff / 60;

    switch (i) {
    case 0:
        *r = rgb_max;
        *g = rgb_min + rgb_adj;
        *b = rgb_min;
        break;
    case 1:
        *r = rgb_max - rgb_adj;
        *g = rgb_max;
        *b = rgb_min;
        break;
    case 2:
        *r = rgb_min;
        *g = rgb_max;
        *b = rgb_min + rgb_adj;
        break;
    case 3:
        *r = rgb_min;
        *g = rgb_max - rgb_adj;
        *b = rgb_max;
        break;
    case 4:
        *r = rgb_min + rgb_adj;
        *g = rgb_min;
        *b = rgb_max;
        break;
    default:
        *r = rgb_max;
        *g = rgb_min;
        *b = rgb_max - rgb_adj;
        break;
    }
}


// void set_pixel_with_random(uint8_t pixel_id, uint8_t r, uint8_t g, uint8_t b, int randomness_max)
// {
//     // WIP:
//     static uint8_t r_offset += (esp_random() % randomness_max);
//     static uint8_t g_offset = g + (esp_random() % randomness_max);
//     static uint8_t b_offset = b + (esp_random() % randomness_max);
//     // ESP_LOGI(TAG, "Setting pixel %d to R:%d G:%d B:%d", pixel_id, r, g, b);

//     led_strip_pixels[pixel_id*3 + 1] = r + r_offset;
//     led_strip_pixels[pixel_id*3 + 0] = g + g_offset;
//     led_strip_pixels[pixel_id*3 + 2] = b + b_offset;
// }

void set_pixel(uint8_t pixel_id, uint8_t r, uint8_t g, uint8_t b)
{
    // ESP_LOGI(TAG, "Setting pixel %d to R:%d G:%d B:%d", pixel_id, r, g, b);

    led_strip_pixels[pixel_id*3 + 1] = r;
    led_strip_pixels[pixel_id*3 + 0] = g;
    led_strip_pixels[pixel_id*3 + 2] = b;
}

int convert_map_id(int id)
{
    int ret = 0;
    if (id < 8) // top row
    {
        // id 0 -> 60
        // id 7 -> 53
        ret = 53 + (7 - (id - 0));
    }
    else if (id < 16) // 2nd row
    {
        // id 8 -> 45
        // id 15 -> 52
        ret = 45 + (id - 8);
    }
    else if (id < 24) // 3rd row
    {
        // id 16 -> 44
        // id 23 -> 37
        ret = 37 + (7 - (id - 16));
    }
    else if (id < 29) // eye row
    {
        // id 24 -> 32
        // id 28 -> 36
        ret = 32 + (id - 24);
    }
    else if (id < 37) // 5th row
    {
        // id 29 -> 31
        // id 36 -> 24
        ret = 24 + (7 - (id - 29));
    }
    else if (id < 45) // 6th row
    {
        // id 37 -> 16
        // id 44 -> 23
        ret = 16 + (id - 37);
    }
    else if (id < 53) // 7th row
    {
        // id 45 -> 15
        // id 52 -> 8
        ret = 8 + (7 - (id - 45));
    }
    else if (id < 61) // 8th row
    {
        // id 53 -> 0
        // id 60 -> 7
        ret = id - 53;
    }

    // ESP_LOGI(TAG, "Converting id %d to %d", id, ret);
    return ret;
}

void set_steve()
{
    const int HAIR = 0;
    const int mOUTh = 1;
    const int NosE = 2;
    const int s1 = 3;
    const int s2 = 4;
    const int eye = 5;
    int ids[EXAMPLE_LED_NUMBERS] =
    {
        HAIR,       HAIR,       HAIR,       HAIR,       HAIR,       HAIR,       HAIR,       HAIR,

        HAIR,       HAIR,       HAIR,       HAIR,       HAIR,       HAIR,       HAIR,       HAIR,

        HAIR,       s1,         s1,         s1,         s1,         s1,         s1,         HAIR,

        s1,         eye,                          s1,                           eye,        s1,

        s1,         s1,         s2,         NosE,       NosE,       s2,         s1,         s1,

        s1,         s2,         mOUTh,      s1,         s1,         mOUTh,      s2,         s2,

        s2,         s1,         mOUTh,      mOUTh,      mOUTh,      mOUTh,      s1,         s1,

        s1,         s1,         s2,         s1,         s2,         s2,         s1,         s1
    };

    for (int pixel = 0; pixel < sizeof(ids)/sizeof(ids[0]); pixel++)
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        switch (ids[pixel])
        {
            case HAIR: r = 17, g = 9; b = 2;
                break;
            case mOUTh: r = 14, g = 4;
                break;
            case NosE: r = 25, g = 9; b = 2;
                break;
            case s1:  r = 139; g = 69; b = 19;
                break;
            case s2:  r = 160; g = 82; b = 45;
                break;
            case eye:  r = 100; g = 100; b = 100;
                break;
            default:
                break;
        }

        set_pixel(convert_map_id(pixel), r, g, b);
    }
}

void set_entity_303_hood()
{
    const int white = 0;
    const int black = 1;
    const int eyes = 2;
    const int gray = 3;
    int ids[EXAMPLE_LED_NUMBERS] =
    {
        gray ,      gray ,      white,       white,       white,       white,       gray,       gray,

        gray ,      gray ,      white,       black,       black,       white,       gray,       gray,

        gray ,      white,      black,       black,       black,       black,       gray ,      gray,

        gray ,      gray ,                        black,                            black,      gray,

        white,      eyes,       black,       black,       black,       black,       eyes,       white,

        white,      gray ,      black,       black,       black,       black,       gray ,      white,

        gray ,      white,      black,       black,       black,       black,       white,      gray,

        gray ,      gray ,      black,       black,       black,       black,       gray,       gray
    };

    for (int pixel = 0; pixel < sizeof(ids)/sizeof(ids[0]); pixel++)
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        switch (ids[pixel])
        {
            case white: r = 200; g = 200; b = 200;
                break;
            case black:
                break;
            case eyes: r = 255;
                break;
            case gray: r = 50; g = 50; b = 50;
                break;
            default:
                break;
        }

        set_pixel(convert_map_id(pixel), r, g, b);
    }
}

void set_entity_303_no_hood()
{
    const int white = 0;
    const int black = 1;
    const int eyes = 2;
    const int gray = 3;
    int ids[EXAMPLE_LED_NUMBERS] =
    {
        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,                        black,                            black,      black,

        black,      eyes,       eyes,        black,       black,       eyes,        eyes,       black,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black
    };

    for (int pixel = 0; pixel < sizeof(ids)/sizeof(ids[0]); pixel++)
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        switch (ids[pixel])
        {
            case white: r = 200; g = 200; b = 200;
                break;
            case black:
                break;
            case eyes: r = 255;
                break;
            case gray: r = 50; g = 50; b = 50;
                break;
            default:
                break;
        }

        set_pixel(convert_map_id(pixel), r, g, b);
    }
}



void set_enderman(float intensity)
{
    const int white = 0;
    const int black = 1;
    const int eyes = 2;
    const int gray = 3;
    int ids[EXAMPLE_LED_NUMBERS] =
    {
        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,                        black,                            black,      black,

        white,      eyes,       white,       black,       black,      white,       eyes,      white,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black,

        black,      black,      black,       black,       black,       black,       black,      black
    };

    for (int pixel = 0; pixel < sizeof(ids)/sizeof(ids[0]); pixel++)
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        switch (ids[pixel])
        {
            case white: r = (uint8_t)(intensity * 70.0); g = (uint8_t)(30.0 * intensity); b = (uint8_t)(intensity * 100.0);
                break;
            case black:
                break;
            case eyes: r = (uint8_t)(intensity * 200.0); g = (uint8_t)(30.0 * intensity); b = (uint8_t)(intensity * 255.0);
                break;
            case gray: r = 50; g = 50; b = 50;
                break;
            default:
                break;
        }

        set_pixel(convert_map_id(pixel), r, g, b);
    }
}

void set_creeper()
{
    const int white1 = 0;
    const int white2 = 1;
    const int gl = 2;
    const int gm = 3;
    const int gh = 4;
    const int gbl = 5;
    const int gbh = 6;
    const int black = 7;
    int ids[EXAMPLE_LED_NUMBERS] =
    {
        gh   ,      gl   ,      gm   ,       white1,      white2,      gbh  ,       gm   ,      gl,

        gl   ,      gbl  ,      gm   ,       gm   ,       gl   ,       gbl  ,       gl   ,      white1,

        gm   ,      black,      black,       gbh  ,       gbl  ,       black,       black,      white2,

        gm   ,      black,                        gl   ,                            black,      gm,

        gm   ,      gh   ,       gbh  ,        black,       black,       white2,       gl  ,       gh,

        gbh  ,      gl   ,      black,       black,       black,       black,       gh   ,      white2,

        white2,     gm   ,      black,       black,       black,       black,       gm   ,      gl,

        gbh  ,      gh   ,      black,       gbh  ,       gh   ,       black,       gl   ,      gh
    };

    for (int pixel = 0; pixel < sizeof(ids)/sizeof(ids[0]); pixel++)
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        switch (ids[pixel])
        {
            case white1: r = 20; g = 20; b = 20;
                break;
            case white2: r = 60; g = 60; b = 60;
                break;
            case gl: g = 50;
                break;
            case gm: g = 150;
                break;
            case gh: g = 255;
                break;
            case gbl: g = 50; r = 0, b = 1;
                break;
            case gbh: g = 255; r = 0, b = 1;
                break;
            case black:
                break;
            default:
                break;
        }

        set_pixel(convert_map_id(pixel), r, g, b);
    }
}

void set_uniform(uint8_t r, uint8_t g, uint8_t b)
{
    for (int pixel = 0; pixel < EXAMPLE_LED_NUMBERS; pixel++)
    {
        set_pixel(convert_map_id(pixel), r, g, b);
    }
}

static void IRAM_ATTR gpio_isr_handler(void* arg)
{
    uint32_t gpio_num = (uint32_t) arg;
    xTimerStartFromISR(debounce_timer, 0);
}

static void debounce_timer_callback(TimerHandle_t xTimer)
{
    // Handle button press after debounce period
    // uint32_t gpio_num = (uint32_t) pvTimerGetTimerID(xTimer);
    ESP_LOGI(TAG, "Debounced button press detected on GPIO");
    // You can add additional logic here if needed
    if (gpio_get_level(BUTTON_INPUT_GPIO) == 0)
    {
        ESP_LOGI(TAG, "Button pressed, setting entity 303");
        mode++;
        if (mode >= mode_count)
        {
            mode = 0;
        }
    }
}


void app_main(void)
{
    ESP_LOGI(TAG, "Create RMT TX channel");
    rmt_channel_handle_t led_chan = NULL;
    rmt_tx_channel_config_t tx_chan_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT, // select source clock
        .gpio_num = RMT_LED_STRIP_GPIO_NUM,
        .mem_block_symbols = 64, // increase the block size can make the LED less flickering
        .resolution_hz = RMT_LED_STRIP_RESOLUTION_HZ,
        .trans_queue_depth = 4, // set the number of transactions that can be pending in the background
    };
    ESP_ERROR_CHECK(rmt_new_tx_channel(&tx_chan_config, &led_chan));

    ESP_LOGI(TAG, "Install led strip encoder");
    rmt_encoder_handle_t led_encoder = NULL;
    led_strip_encoder_config_t encoder_config = {
        .resolution = RMT_LED_STRIP_RESOLUTION_HZ,
    };
    ESP_ERROR_CHECK(rmt_new_led_strip_encoder(&encoder_config, &led_encoder));

    ESP_LOGI(TAG, "Enable RMT TX channel");
    ESP_ERROR_CHECK(rmt_enable(led_chan));

    ESP_LOGI(TAG, "Start LED rainbow chase");
    rmt_transmit_config_t tx_config = {
        .loop_count = 0, // no transfer loop
    };

    debounce_timer = xTimerCreate("debounce_timer", pdMS_TO_TICKS(50), pdFALSE, (void*) 1, debounce_timer_callback);

    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_NEGEDGE;
    //bit mask of the pins, use GPIO4/5 here
    io_conf.pin_bit_mask = 1 << BUTTON_INPUT_GPIO;
    //set as input mode
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pull_down_en = 0;
    io_conf.pull_up_en = 1;
    gpio_config(&io_conf);

    gpio_install_isr_service(0);
    //hook isr handler for specific gpio pin
    gpio_isr_handler_add(BUTTON_INPUT_GPIO, gpio_isr_handler, (void*) BUTTON_INPUT_GPIO);

    int current_mode = -1;

    int creeper_flash_duration = 0;

    float red_explosion_intensity = 1.0;
    float green_explosion_intensity = 0.0;

    float enderman_eyes_intensity = 0.7;
    float enderman_eyes_increment = -0.01;

    while (1)
    {
        if (mode != current_mode)
        {
            current_mode = mode;
            switch (mode)
            {
            case 0:
                set_steve();
                break;
            case 1:
                set_entity_303_hood();
                break;
            case 2:
                set_creeper();
                break;
            case 3:
                set_uniform(100, 100, 100);
                break;
            case 4:
                red_explosion_intensity = 1.0;
                green_explosion_intensity = 0.0;
                set_uniform((uint8_t)(255 * red_explosion_intensity), (uint8_t)(255 * green_explosion_intensity), 0);
                break;
            case 5:
                set_enderman(0.7);
                break;

            case 6:
                enderman_eyes_intensity = 100.0; // overflow causing chaos
                enderman_eyes_increment = -0.1;
                break;

            default:
                break;
            }

            ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
            ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
        }

        if (mode == 3)
        {
            if (creeper_flash_duration >= 0)
            {
                creeper_flash_duration += WAIT_CYCLE_MS;
                if (creeper_flash_duration >= 400)
                {
                    set_creeper();
                    ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                    ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                    creeper_flash_duration = -10;
                }
            }
            else
            {
                creeper_flash_duration -= WAIT_CYCLE_MS;
                if (creeper_flash_duration <= -400)
                {
                    set_uniform(100, 100, 100);
                    ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                    ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                    creeper_flash_duration = 0;
                }
            }
        }

        // Red to orange to yellow with fading
        if ((mode == 4) && (red_explosion_intensity > 0.0))
        {
            ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
            set_uniform((uint8_t)(255 * red_explosion_intensity), (uint8_t)(50 * green_explosion_intensity), 0);
            ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
            red_explosion_intensity -= 0.002;
            if (red_explosion_intensity <= 0.85)
            {
                green_explosion_intensity += 0.005;
                if (green_explosion_intensity > red_explosion_intensity)
                {
                    green_explosion_intensity = red_explosion_intensity;
                }
            }
            else if (red_explosion_intensity <= 0.0)
            {
                red_explosion_intensity = 0.0;
                green_explosion_intensity = 0.0;
            }
        }

        // if (mode == 4)
        // {
        //     ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
        //     set_enderman(enderman_eyes_intensity);
        //     ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
        //     enderman_eyes_intensity += enderman_eyes_increment;
        //     if (enderman_eyes_intensity <= 0.0)
        //     {
        //         enderman_eyes_intensity = 0.0;
        //         enderman_eyes_increment = 0.01;
        //     }
        //     else if (enderman_eyes_intensity >= 1.0)
        //     {
        //         enderman_eyes_intensity = 1.0;
        //         enderman_eyes_increment = -0.01;
        //     }
        // }

        // if (mode == 5)
        // {
        //     ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
        //     set_enderman(enderman_eyes_intensity);
        //     ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
        //     enderman_eyes_intensity += enderman_eyes_increment;
        //     if (enderman_eyes_intensity <= 0.0)
        //     {
        //         enderman_eyes_intensity = 0.0;
        //         enderman_eyes_increment = 0.1;
        //     }
        //     else if (enderman_eyes_intensity >= 100.0)
        //     {
        //         enderman_eyes_intensity = 100.0;
        //         enderman_eyes_increment = -0.1;
        //     }
        // }

        vTaskDelay(pdMS_TO_TICKS(WAIT_CYCLE_MS));
    }
}
