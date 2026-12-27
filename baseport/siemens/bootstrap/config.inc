	GBLL	CFG_CPU_ARM926J

; The bootcore starts the image whose header at offset 0x30 holds the entry point and "CJKT"
	GBLL	CFG_CustomVectors

	INIT_NUMERIC_CONSTANT	CFG_HWVD, 0x09880001
; GPIO_RF_CLK drives the reset input of the flash
	INIT_NUMERIC_CONSTANT	CFG_FlashResetGpio, 59

	END
