// Table 21-7 with Table 20-3: without a $timeformat call, %t reads in units of
// the smallest time precision of all `timescale directives, here 1 ps, and not of
// the precision of the calling module.
`timescale 1ns/1ps
module finer;
endmodule

`timescale 1ns/100ps
module top;
  integer code;
  realtime t;
  finer u ();
  initial begin
    code = $sscanf("1500", "%t", t);
    $display("%0d %0.3f", code, t);
  end
endmodule
