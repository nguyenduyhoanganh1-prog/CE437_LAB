/**
 * @file  can.h
 * @brief Host-test fake of the CubeMX can.h. NOT part of the firmware build.
 *
 * Declares only the HAL subset used by can_port.c. Constant values match
 * STM32F4 HAL V1.28.3.
 */
#ifndef FAKE_CAN_H
#define FAKE_CAN_H

#include <stdint.h>

typedef enum { HAL_OK = 0, HAL_ERROR = 1 } HAL_StatusTypeDef;
typedef enum { DISABLE = 0, ENABLE = 1 } FunctionalState;

/* Values from stm32f405xx.h. */
typedef enum {
    CAN1_TX_IRQn = 19,
    CAN1_RX0_IRQn = 20,
    CAN1_SCE_IRQn = 22,
    CAN2_TX_IRQn = 63,
    CAN2_RX0_IRQn = 64,
    CAN2_SCE_IRQn = 66
} IRQn_Type;

void HAL_NVIC_SetPriority(IRQn_Type irq, uint32_t preempt, uint32_t sub);

typedef struct {
    volatile uint32_t ESR;
    volatile uint32_t IER;
} CAN_TypeDef;

#define __HAL_CAN_ENABLE_IT(handle, its)  (((handle)->Instance->IER) |= (its))
#define __HAL_CAN_DISABLE_IT(handle, its) (((handle)->Instance->IER) &= ~(its))

typedef struct {
    CAN_TypeDef *Instance;
    volatile uint32_t ErrorCode;
} CAN_HandleTypeDef;

typedef struct {
    uint32_t FilterIdHigh, FilterIdLow, FilterMaskIdHigh, FilterMaskIdLow;
    uint32_t FilterFIFOAssignment, FilterBank, FilterMode, FilterScale;
    uint32_t FilterActivation, SlaveStartFilterBank;
} CAN_FilterTypeDef;

typedef struct {
    uint32_t StdId, ExtId, IDE, RTR, DLC;
    FunctionalState TransmitGlobalTime;
} CAN_TxHeaderTypeDef;

typedef struct {
    uint32_t StdId, ExtId, IDE, RTR, DLC, Timestamp, FilterMatchIndex;
} CAN_RxHeaderTypeDef;

#define CAN_FILTERMODE_IDMASK       (0x00000000U)
#define CAN_FILTERSCALE_32BIT       (0x00000001U)
#define CAN_FILTER_FIFO0            (0x00000000U)
#define CAN_FILTER_ENABLE           (0x00000001U)
#define CAN_ID_STD                  (0x00000000U)
#define CAN_ID_EXT                  (0x00000004U)
#define CAN_RTR_DATA                (0x00000000U)
#define CAN_RTR_REMOTE              (0x00000002U)
#define CAN_TX_MAILBOX0             (0x00000001U)
#define CAN_TX_MAILBOX1             (0x00000002U)
#define CAN_TX_MAILBOX2             (0x00000004U)
#define CAN_RX_FIFO0                (0x00000000U)
#define CAN_IT_TX_MAILBOX_EMPTY     (0x00000001U)
#define CAN_IT_RX_FIFO0_MSG_PENDING (0x00000002U)
#define CAN_IT_RX_FIFO0_OVERRUN     (0x00000008U)
#define CAN_IT_ERROR_WARNING        (0x00000100U)
#define CAN_IT_ERROR_PASSIVE        (0x00000200U)
#define CAN_IT_BUSOFF               (0x00000400U)
#define CAN_IT_LAST_ERROR_CODE      (0x00000800U)
#define CAN_IT_ERROR                (0x00008000U)
#define HAL_CAN_ERROR_NONE          (0x00000000U)
#define HAL_CAN_ERROR_EPV           (0x00000002U)
#define HAL_CAN_ERROR_BOF           (0x00000004U)
#define HAL_CAN_ERROR_STF           (0x00000008U)
#define HAL_CAN_ERROR_FOR           (0x00000010U)
#define HAL_CAN_ERROR_ACK           (0x00000020U)
#define HAL_CAN_ERROR_BR            (0x00000040U)
#define HAL_CAN_ERROR_BD            (0x00000080U)
#define HAL_CAN_ERROR_CRC           (0x00000100U)
#define HAL_CAN_ERROR_RX_FOV0       (0x00000200U)
#define HAL_CAN_ERROR_TX_ALST0      (0x00000800U)
#define HAL_CAN_ERROR_TX_TERR0      (0x00001000U)
#define HAL_CAN_ERROR_TX_ALST1      (0x00002000U)
#define HAL_CAN_ERROR_TX_TERR1      (0x00004000U)
#define HAL_CAN_ERROR_TX_ALST2      (0x00008000U)
#define HAL_CAN_ERROR_TX_TERR2      (0x00010000U)
#define CAN_ESR_EPVF                (0x00000002U)
#define CAN_ESR_BOFF                (0x00000004U)
#define CAN_ESR_TEC_Pos             (16U)
#define CAN_ESR_TEC                 (0x00FF0000U)
#define CAN_ESR_REC_Pos             (24U)
#define CAN_ESR_REC                 (0xFF000000U)

extern CAN_HandleTypeDef hcan1;
extern CAN_HandleTypeDef hcan2;

HAL_StatusTypeDef HAL_CAN_ConfigFilter(CAN_HandleTypeDef *hcan, const CAN_FilterTypeDef *config);
HAL_StatusTypeDef HAL_CAN_Init(CAN_HandleTypeDef *hcan);
HAL_StatusTypeDef HAL_CAN_Start(CAN_HandleTypeDef *hcan);
HAL_StatusTypeDef HAL_CAN_ActivateNotification(CAN_HandleTypeDef *hcan, uint32_t its);
HAL_StatusTypeDef HAL_CAN_AddTxMessage(CAN_HandleTypeDef *hcan, const CAN_TxHeaderTypeDef *header,
                                       const uint8_t data[], uint32_t *mailbox);
HAL_StatusTypeDef HAL_CAN_GetRxMessage(CAN_HandleTypeDef *hcan, uint32_t fifo,
                                       CAN_RxHeaderTypeDef *header, uint8_t data[]);
HAL_StatusTypeDef HAL_CAN_ResetError(CAN_HandleTypeDef *hcan);
HAL_StatusTypeDef HAL_CAN_AbortTxRequest(CAN_HandleTypeDef *hcan, uint32_t mailboxes);
uint32_t HAL_CAN_GetTxMailboxesFreeLevel(const CAN_HandleTypeDef *hcan);

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan);
void HAL_CAN_TxMailbox0CompleteCallback(CAN_HandleTypeDef *hcan);
void HAL_CAN_TxMailbox1CompleteCallback(CAN_HandleTypeDef *hcan);
void HAL_CAN_TxMailbox2CompleteCallback(CAN_HandleTypeDef *hcan);
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan);

uint32_t __get_PRIMASK(void);
void __set_PRIMASK(uint32_t value);
void __disable_irq(void);

#endif /* FAKE_CAN_H */
