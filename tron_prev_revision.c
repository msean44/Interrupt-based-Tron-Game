#include <unistd.h>
#include <stdio.h>
#include <stdbool.h>

/*******************************************************************************
 * This file provides address values that exist in the DE10-Lite Computer
 * This file also works for DE1-SoC, except change #define DE10LITE to 0
 ******************************************************************************/

#ifndef __SYSTEM_INFO__
#define __SYSTEM_INFO__

#define DE10LITE 0 // change to 0 for CPUlator or DE1-SoC, 1 for DE10-Lite

/* do not change anything after this line */

#if DE10LITE
 #define BOARD				"DE10-Lite"
 #define MAX_X		160
 #define MAX_Y		120
 #define YSHIFT		  8
#else
 #define MAX_X		320
 #define MAX_Y		240
 #define YSHIFT		  9
#endif


/* Memory */
#define SDRAM_BASE			0x00000000
#define SDRAM_END			0x03FFFFFF
#define FPGA_PIXEL_BUF_BASE		0x08000000
#define FPGA_PIXEL_BUF_END		0x0800FFFF
#define FPGA_CHAR_BASE			0x09000000
#define FPGA_CHAR_END			0x09001FFF

/* Devices */
#define LED_BASE			0xFF200000
#define LEDR_BASE			0xFF200000
#define HEX3_HEX0_BASE			0xFF200020
#define HEX5_HEX4_BASE			0xFF200030
#define SW_BASE				0xFF200040
#define KEY_BASE			0xFF200050
#define JP1_BASE			0xFF200060
#define ARDUINO_GPIO			0xFF200100
#define ARDUINO_RESET_N			0xFF200110
#define JTAG_UART_BASE			0xFF201000
#define TIMER_BASE			0xFF202000
#define TIMER_2_BASE			0xFF202020
#define MTIMER_BASE			0xFF202100
#define RGB_RESAMPLER_BASE    		0xFF203010
#define PIXEL_BUF_CTRL_BASE		0xFF203020
#define CHAR_BUF_CTRL_BASE		0xFF203030
#define ADC_BASE			0xFF204000
#define ACCELEROMETER_BASE		0xFF204020

/* Nios V memory-mapped registers */
#define MTIME_BASE             		0xFF202100

#endif

#define CLOCK_RATE 100000000

typedef uint16_t pixel_t;

volatile pixel_t *pVGA = (pixel_t *)FPGA_PIXEL_BUF_BASE;

const pixel_t blk = 0x0000;
const pixel_t wht = 0xffff;
const pixel_t red = 0xf800;
const pixel_t grn = 0x07e0;
const pixel_t blu = 0x001f;

volatile uint32_t *KEY_ptr = (uint32_t *)KEY_BASE;
volatile uint32_t *HEX_display_ptr = (uint32_t *)HEX3_HEX0_BASE; 
volatile uint32_t *SW_ptr = (uint32_t *)SW_BASE;
volatile uint32_t *mtime_ptr = (uint32_t *)MTIME_BASE;
const uint64_t PERIOD = (uint64_t)CLOCK_RATE; // 100M

typedef enum {
	RIGHT,
	LEFT,
	UP,
	DOWN
} Direction;

typedef struct {
	int x;
	int y;
	Direction dir;
	pixel_t colour;
	bool alive;
	int counter;
} Player;

//Global variables
Player human;
Player robot;

const int half_y = MAX_Y/2;
const int half_x = MAX_X/2;

pixel_t checkColor = blk, robCheckColor = blk, robMasterCheckColor = blk;
pixel_t colour;
bool rising_key0 = 0, rising_key1 = 0;
bool key0 = 0, key1 = 0;
bool prev_key0 = 0, prev_key1 = 0;
Direction initialDir;
int dx = 0, dy = 0;
bool reset = 0, start = 1;
uint32_t SW;
long int period;

//Counter
int counter = 0;

void set_mtimer(volatile uint32_t *time_ptr, uint64_t new_time64){
	*(time_ptr+0) = (uint32_t)0;
	// prevent hi from increasing before setting lo
	*(time_ptr+1) = (uint32_t)(new_time64>>32);
	// set hi part
	*(time_ptr+0) = (uint32_t)new_time64;
	// set lo part
}

uint64_t get_mtimer( volatile uint32_t *time_ptr)
{
	uint32_t mtime_h, mtime_l;
	// can only read 32b at a time
	// hi part may increment between reading hi and lo
	// if it increments, re-read lo and hi again
	do {
	mtime_h = *(time_ptr+1); // read mtime-hi
	mtime_l = *(time_ptr+0); // read mtime-lo
	} while( mtime_h != *(time_ptr+1) );
	// if mtime-hi has changed, repeat
	// return 64b result

	return ((uint64_t)mtime_h << 32) | mtime_l ;
}

void setup_mtimecmp(){
	uint64_t mtime64 = get_mtimer( mtime_ptr );
	// read current mtime (counter)
	mtime64 = (mtime64/period+1) * period;
	// compute end of next time PERIOD
	set_mtimer( mtime_ptr+2, mtime64 );
	// write first mtimecmp ("+2" == mtimecmp)
}

void delay( int period )
{
	uint64_t initial_mtime = get_mtimer(mtime_ptr);
	uint64_t mtime = get_mtimer(mtime_ptr);

	uint64_t next_time = initial_mtime + period;

	while(mtime < next_time){
		mtime = get_mtimer(mtime_ptr);
	}

}

void drawPixel( int y, int x, pixel_t colour )
{
	*(pVGA + (y<<YSHIFT) + x ) = colour;
}

pixel_t makePixel( uint8_t r8, uint8_t g8, uint8_t b8 )
{
	// inputs: 8b of each: red, green, blue
	const uint16_t r5 = (r8 & 0xf8)>>3; // keep 5b red
	const uint16_t g6 = (g8 & 0xfc)>>2; // keep 6b green
	const uint16_t b5 = (b8 & 0xf8)>>3; // keep 5b blue
	return (pixel_t)( (r5<<11) | (g6<<5) | b5 );
}

void rect( int y1, int y2, int x1, int x2, pixel_t c )
{
	for( int y=y1; y<y2; y++ )
		for( int x=x1; x<x2; x++ )
			drawPixel( y, x, c );
}

pixel_t readPixel(int y, int x){
	return *(pVGA + (y<<YSHIFT) + x );
}

int prevHumanCounter = 0, prevRobotCounter = 0;

void mtimer_ISR(void)
{
	uint64_t mtimecmp64 = get_mtimer( mtime_ptr+2 );
	// read mtimecmp
	mtimecmp64 += period;
	// time of future irq = one period in future
	set_mtimer( mtime_ptr+2, mtimecmp64 );
	// write next mtimecmp
	counter = counter + 1; // intended side effect

	//Master start
	if(start == 1){
		human.counter = 0;
		robot.counter = 0;

		human.x = half_x;
		human.y = half_y;
		human.dir = RIGHT;
		human.colour = blu;
		human.alive = 1;

		robot.x = half_x;
		robot.y = half_y;
		robot.dir = LEFT;
		robot.colour = red;
		robot.alive = 1;
		start = 0;

		rect( 0, MAX_Y, 0, MAX_X, blk ); //black screen
		
		//White border
		rect(0, MAX_Y, 0, MAX_X/20, wht);
		rect(0, MAX_Y, MAX_X-(MAX_X/20), MAX_X, wht);
		rect(0, MAX_Y/20, 0, MAX_X, wht);
		rect(MAX_Y-(MAX_Y/20), MAX_Y, 0, MAX_X, wht);

		//obstacles
		rect(56, 58, 74, 76, wht);
		rect(76, 78, half_x+10, half_x+12, wht);
		rect(MAX_Y/20, MAX_Y/20+2, half_x-1, half_x+1, wht);
	}

	//Master loop
	if (human.counter < 10 && robot.counter < 10){

		//HEX display
		switch(human.counter){
			case 0: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x3F; break;
			case 1: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x06; break;
			case 2: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x5B; break;
			case 3: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x4F; break;
			case 4: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x66; break;
			case 5: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x6D; break;
			case 6: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x7D; break;
			case 7: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x07; break;
			case 8: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x7F; break;
			case 9: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x6F; break;
		}

		switch(robot.counter){
			case 0: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x3F << 24); break;
			case 1: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x06 << 24); break;
			case 2: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x5B << 24); break;
			case 3: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x4F << 24); break;
			case 4: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x66 << 24); break;
			case 5: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x6D << 24); break;
			case 6: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x7D << 24); break;
			case 7: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x07 << 24); break;
			case 8: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x7F << 24); break;
			case 9: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x6F << 24); break;
		}


		//variable reset
		if(reset == 1){
		human.x = half_x;
		human.y = half_y;
		human.dir = RIGHT;
		human.colour = blu;
		human.alive = 1;

		robot.x = half_x;
		robot.y = half_y;
		robot.dir = LEFT;
		robot.colour = red;
		robot.alive = 1;
		reset = 0;	
		
		rect( 0, MAX_Y, 0, MAX_X, blk ); //black screen
		
		//White border
		rect(0, MAX_Y, 0, MAX_X/20, wht);
		rect(0, MAX_Y, MAX_X-(MAX_X/20), MAX_X, wht);
		rect(0, MAX_Y/20, 0, MAX_X, wht);
		rect(MAX_Y-(MAX_Y/20), MAX_Y, 0, MAX_X, wht);

		//obstacles
		rect(56, 58, 74, 76, wht);
		rect(76, 78, half_x+10, half_x+12, wht);
		rect(MAX_Y/20, MAX_Y/20+2, half_x-1, half_x+1, wht);
		}

		if(human.alive && robot.alive){ //Checks if hits a colour
			SW = *SW_ptr;
			dx = 0;
			dy = 0;
			colour = human.colour; //blue
			uint32_t key_value = *KEY_ptr;   // read all KEY bits

			//Rising edge
			key0 = (key_value & 0x1);
			key1 = (key_value & 0x2);

			rising_key0 = key0 && !prev_key0;
			rising_key1 = key1 && !prev_key1;

			//Starting out horizontally
			if((human.dir == LEFT || human.dir == RIGHT)) {

				//Draw -> Check next step -> increment to move
				drawPixel( human.y, human.x       , colour );
			
				switch(human.dir){
					case RIGHT: dx = +1; break;
					case LEFT: dx = -1; break;
					case UP: dy = -1; break;
					case DOWN: dy = +1; break;
				}			
				
				if(human.x < MAX_X-(MAX_X/20) && human.x > MAX_X/20){
					checkColor = readPixel(human.y+dy, human.x+dx);
					
					if (checkColor != blk){
						human.alive = 0;
						robot.counter++;
						reset = 1;
					}
					else if (checkColor == blk){
						human.alive = 1;
					}
				}
				else {human.alive = 0;
					robot.counter++;
					reset = 1;}

				//Movement
				if(human.dir == RIGHT)
					human.x++;
				else if(human.dir == LEFT)
					human.x--; 

				//Changing directions
				if(rising_key0){ //KEY0 is pressed
					human.dir = UP;
				}
				else if(rising_key1){ //KEY1 is pressed
						human.dir = DOWN;
				}
				else human.dir = human.dir;

			}

			else if((human.dir == UP || human.dir == DOWN)) {

				//Draw -> Check next step -> increment to move
				drawPixel( human.y, human.x       , colour ); //Draw pixel

						
				switch(human.dir){
					case RIGHT: dx = +1; break;
					case LEFT: dx = -1; break;
					case UP: dy = -1; break;
					case DOWN: dy = +1; break;
				}
						
				if(human.y < MAX_Y-(MAX_Y/20) && human.y > MAX_Y/20){ //Check next step
					checkColor = readPixel(human.y+dy, human.x+dx);
					
					if (checkColor != blk){
						human.alive = 0;
						robot.counter++;
						reset = 1;
					}
					else if (checkColor == blk){
						human.alive = 1;
					}

				if(human.dir == UP) //Increment to move
					human.y--;
				else if (human.dir == DOWN)
					human.y++;

				if((rising_key0)){ //KEY0 is pressed
					human.dir = RIGHT;
				}
				else if((rising_key1)){ //KEY1 is pressed
					human.dir = LEFT;
				}
				else human.dir = human.dir;

				}
				else {human.alive = 0;
				robot.counter++;
				reset = 1;}	
			}

			prev_key0 = key0;
			prev_key1 = key1;

			/**********************************
			**********************************
			ROBOT
			**********************************
			**********************************/

			dx = 0;
			dy = 0;
			
			//Draw -> Check next step -> increment to move
			drawPixel(robot.y, robot.x, robot.colour);

			switch(robot.dir){
			case RIGHT: dx = +1; break;
			case LEFT: dx = -1; break;
			case UP: dy = -1; break;
			case DOWN: dy = +1; break;
			}

			//Robot movement
			if(robot.x < MAX_X-(MAX_X/20) && robot.x > MAX_X/20 && robot.y < MAX_Y-(MAX_Y/20) && robot.y > MAX_Y/20){
				robot.alive = 1;
				robMasterCheckColor = readPixel(robot.y+dy, robot.x+dx);
				robCheckColor = readPixel(robot.y+(2*dy), robot.x+(2*dx));
				initialDir = robot.dir;
				
				if ((robMasterCheckColor != blk || (robCheckColor != blk)) && ((robot.dir == UP) || (robot.dir == DOWN))){
					robot.dir = LEFT;
					dx=0; dy=0;

					switch(robot.dir){
					case RIGHT: dx = +1; break;
					case LEFT: dx = -1; break;
					case UP: dy = -1; break;
					case DOWN: dy = +1; break;
					}

					if(readPixel(robot.y+(2*dy), robot.x+(2*dx)) != blk){
						robot.dir = RIGHT;
						dx=0; dy=0;

						switch(robot.dir){
						case RIGHT: dx = +1; break;
						case LEFT: dx = -1; break;
						case UP: dy = -1; break;
						case DOWN: dy = +1; break;
						}

						if(readPixel(robot.y+(2*dy), robot.x+(2*dx)) != blk){
						robot.dir = initialDir;
						}
					}
				}
			
				else if ((robMasterCheckColor != blk || (robCheckColor != blk)) && ((robot.dir == LEFT) || (robot.dir == RIGHT))){
					robot.dir = UP;
					dx=0; dy=0;

					switch(robot.dir){
					case RIGHT: dx = +1; break;
					case LEFT: dx = -1; break;
					case UP: dy = -1; break;
					case DOWN: dy = +1; break;
					}
					
					if(readPixel(robot.y+(2*dy), robot.x+(2*dx)) != blk){
						robot.dir = DOWN;
						dx=0; dy=0;

						switch(robot.dir){
						case RIGHT: dx = +1; break;
						case LEFT: dx = -1; break;
						case UP: dy = -1; break;
						case DOWN: dy = +1; break;
						}

						if(readPixel(robot.y+(2*dy), robot.x+(2*dx)) != blk){
						robot.dir = initialDir;
						}
					}
				}
				else if (robMasterCheckColor == blk && robCheckColor == blk) robot.dir = initialDir;
				else if (robMasterCheckColor != blk){
					human.counter++;
					robot.alive = 0;
					reset = 1;}
			}
			else {robot.alive = 0;
				human.counter++;
				reset = 1;}

			if(robot.dir == RIGHT) robot.x++;
			else if (robot.dir == LEFT) robot.x--;
			else if (robot.dir == UP) robot.y--;
			else if (robot.dir == DOWN) robot.y++;
		}

		/*
		printf("Points:\n");
		printf("Human: %d\t\tRobot: %d\n\n", human.counter, robot.counter);
		*/
	}
}

static void handler(void) __attribute__ ((interrupt ("machine")));

void handler(void)
{
	int mcause_value;
	// inline assembly, links register %0 to mcause_value
	__asm__ volatile( "csrr %0, mcause" : "=r"(mcause_value) );
	if (mcause_value == 0x80000007) // machine timer
	mtimer_ISR();
}

void setup_cpu_irqs( uint32_t new_mie_value )
{
	uint32_t mstatus_value, mtvec_value, old_mie_value;
	mstatus_value = 0b1000; // interrupt bit mask
	mtvec_value = (uint32_t) &handler; // set trap address
	__asm__ volatile( "csrc mstatus, %0" :: "r"(mstatus_value) );
	// master irq disable
	__asm__ volatile( "csrw mtvec, %0" :: "r"(mtvec_value) );
	// sets handler
	__asm__ volatile( "csrr %0, mie" : "=r"(old_mie_value) );
	__asm__ volatile( "csrc mie, %0" :: "r"(old_mie_value) );
	__asm__ volatile( "csrs mie, %0" :: "r"(new_mie_value) );
	// reads old irq mask, removes old irqs, sets new irq mask
	__asm__ volatile( "csrs mstatus, %0" :: "r"(mstatus_value) );
	// master irq enable
}

int main(void)
{
	SW = *SW_ptr;
	period = PERIOD/(2*(SW+1));
	volatile int *LEDR_ptr = (int *) LEDR_BASE;
	setup_mtimecmp();
	setup_cpu_irqs( 0x80 ); // enable mtimer IRQs

	while (1) {
	SW = *SW_ptr;
	period = PERIOD/(2*(SW+1));
	*LEDR_ptr = counter;

	if(human.counter >= 9 || robot.counter >= 9){
		switch(human.counter){
			case 0: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x3F; break;
			case 1: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x06; break;
			case 2: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x5B; break;
			case 3: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x4F; break;
			case 4: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x66; break;
			case 5: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x6D; break;
			case 6: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x7D; break;
			case 7: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x07; break;
			case 8: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x7F; break;
			case 9: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0xFFFFFF00) | 0x6F; break;
		}

		switch(robot.counter){
			case 0: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x3F << 24); break;
			case 1: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x06 << 24); break;
			case 2: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x5B << 24); break;
			case 3: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x4F << 24); break;
			case 4: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x66 << 24); break;
			case 5: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x6D << 24); break;
			case 6: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x7D << 24); break;
			case 7: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x07 << 24); break;
			case 8: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x7F << 24); break;
			case 9: HEX_display_ptr[0] = (HEX_display_ptr[0] & 0x00FFFFFF) | (0x6F << 24); break;
		}

		break;
	}

	}
}
