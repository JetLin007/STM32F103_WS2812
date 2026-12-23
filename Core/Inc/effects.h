/*
 * effects.h - WS2812 effects (M1..M6) behind WS2812_main()
 */
#ifndef __EFFECTS_H
#define __EFFECTS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Call repeatedly from the main loop; runs one frame of the selected effect. */
void WS2812_main(void);

#ifdef __cplusplus
}
#endif

#endif /* __EFFECTS_H */
