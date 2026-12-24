// 6.6.8, 23.3.3.7.1: an interconnect net has no type of its own; the nets it joins become one
// net, here a wand, and every instance sees its value.
module dut1(inout wire w);
  assign w = 1'b1;
  initial #1 $display("dut1 %b", w);
endmodule

module dut2(inout wand w);
  assign w = 1'b0;
  initial #2 $display("dut2 %b", w);
endmodule

module top;
  interconnect iwire;
  dut1 child1 (iwire);
  dut2 child2 (iwire);
endmodule
