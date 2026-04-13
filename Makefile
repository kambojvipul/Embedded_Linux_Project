CC      = gcc
CFLAGS  = -Wall -Wextra -O2
LDFLAGS = -lpthread
TARGET  = i2c_controller

SRCS    = main.c system.c tca9535.c ltc2499.c filter.c signals.c file_io.c
HDRS    = system.h tca9535.h ltc2499.h filter.h signals.h file_io.h
OBJS    = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(TARGET) $(OBJS)

.PHONY: all clean
