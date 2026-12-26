// Boards without a front panel display: display events are ignored.
#include <stdint.h>
void pm_display_event(uint8_t ScreenID, uint8_t code1, uint8_t code2, const char *event_msg)
{ (void)ScreenID; (void)code1; (void)code2; (void)event_msg; }
