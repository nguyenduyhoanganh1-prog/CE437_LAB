/* Classical CAN frame shared by the driver, the queue and CanTp. */
#ifndef CAN_FRAME_H
#define CAN_FRAME_H

#include <stdbool.h>
#include <stdint.h>

#define CAN_FRAME_DLC_MAX (8U)

typedef struct {
    uint32_t id;
    uint8_t dlc;
    uint8_t data[CAN_FRAME_DLC_MAX];
    bool extended;
    bool remote;
} can_frame_t;

#endif /* CAN_FRAME_H */
