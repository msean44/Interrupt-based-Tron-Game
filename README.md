# Interrupt-based-Tron-Game

Real-time Tron game running on a **100 MHz Nios II soft processor** on the **DE10-Lite FPGA**. 

Implemented a real-time Tron-style game on the DE10-Lite FPGA using a 100 MHz Nios II soft processor. The system uses hardware interrupts for game timing and input handling, while the main program updates the VGA framebuffer and manages game logic. The project demonstrates interrupt-driven embedded architecture, FPGA–software integration, and debugging of concurrency issues between ISR and main execution.

---

## Key Technical Features

### Interrupt-Driven Game Architecture
* **Hardware Timer Interrupt:** Implemented to control player movement and overall game timing.
* **Push-button GPIO Interrupts:** Used to trigger direction changes.
* **Minimal ISR Design:** The ISR remains minimal, setting event flags that the main loop processes to update game state.
* **Concurrency Management:** This architecture prevents long ISR execution and avoids blocking the main program.

### Hardware–Software Integration
* **Processor:** Ran embedded C code on a Nios II soft processor (100 MHz) implemented on the DE10-Lite FPGA.
* **FPGA Peripherals:**
    * **VGA controller** for game display.
    * **Hardware timer** for periodic interrupts.
    * **GPIO buttons** for player input.
    * **Switch inputs** for game speed control.
* **Graphics Rendering:** Rendered by writing directly to a VGA framebuffer in memory.

### Software Debouncing for Input Reliability
* **Mechanical Bounce Protection:** Implemented software debouncing (~450 ms) to prevent multiple interrupts caused by push-button mechanical bounce.
* **Edge-Triggered Detection:** Used edge-triggered GPIO interrupts to detect direction changes reliably.

### Collision Detection and Game Logic
* **Memory Management:** The game stores player trails directly in the framebuffer memory.
* **Pixel Checking:** Collision detection checks the next pixel position ahead of the player to determine whether it overlaps with an existing trail or obstacle.

### AI Opponent
* **Framebuffer Scanning:** Implemented a simple AI opponent that scans surrounding pixels in the framebuffer to determine valid movement directions.
* **Dynamic Pathfinding:** The bot dynamically selects directions that avoid collisions, making gameplay challenging.

### Debugging and Architecture Improvements
* **Refactoring:** Initially implemented game logic inside the interrupt service routine, which caused unstable behavior due to ISR–main loop contention.
* **Stability Gains:** Refactored the design to use flag-based event signaling between ISR and main loop, improving stability and responsiveness.