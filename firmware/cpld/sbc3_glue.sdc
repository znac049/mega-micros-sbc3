# Timing constraints for sbc3_glue: CLK2 is the 40 MHz CPU clock.
# With this, Quartus reports the design's real delays (Compilation
# Report -> TimeQuest Timing Analyzer -> Datasheet Report).
create_clock -name clk2 -period 25.0 [get_ports clk2]