// One $timeformat sets the unit, digits and suffix of %t in every module,
// whatever the module's own unit.
`timescale 1ps / 1ps
module fine;
  initial #2500 $display("fine %t", $realtime);
endmodule

`timescale 1us / 100ns
module coarse;
  initial #1.5 $display("coarse %t", $realtime);
endmodule

`timescale 1ms / 1ms
module top;
  fine   u1();
  coarse u2();
  initial $timeformat(-9, 2, " ns", 0);
endmodule
