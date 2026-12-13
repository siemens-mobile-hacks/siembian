#ifndef PMB8876_UART_H
#define PMB8876_UART_H

enum TUsartWiring { EUsartTwoWire, EUsartRtsCts };

TUsartWiring ConfigureUsartPins(TInt aUnit);

#endif
