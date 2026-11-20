/* Linker script to force our main() function to be used
 * This prevents libpng's pngtest main() from being linked
 */

/* Override the main symbol with our main */
PROVIDE_HIDDEN (__main = main);

/* Force our .text.startup section (where main usually is) to be included first */
SECTIONS
{
  .text :
  {
    *(.text.startup.main)
    *(.text.startup)
    *(.text.main)
    *(.text)
  }
}

/* If pngtest main exists, make it weak */
EXTERN(main);
