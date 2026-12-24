// 3.14.1: a delay is rounded to the precision of the design element holding it, not
// to the time unit and not to a smaller precision elsewhere in the design. By ruling,
// a tie between two steps of the precision rounds away from zero (6.12.1), also when
// the precision is finer than the unit: 2.25 is 2.3, so the last time is 2.8 + 2.3.
`timescale 1ns/1ps
module fine;
  initial #2.756 $display("fine %.3f", $realtime);
endmodule

`timescale 1ns/100ps
module coarse;
  real d = 2.756;
  initial begin
    #d $display("coarse %.3f", $realtime);
    #2.25 $display("coarse tie %.3f", $realtime);
  end
endmodule

module top;
  fine f ();
  coarse c ();
endmodule
