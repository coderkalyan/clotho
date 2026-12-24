// Table 21-7: %t reads a number in the units of $timeformat, rounds it to the
// precision set there and scales it to the time unit of the module. The first
// line is the example in the table.
`timescale 1ns/100ps
module top;
  integer code;
  realtime t;
  initial begin
    $timeformat(-3, 2, " ms", 10);
    code = $sscanf("10.345", "%t", t); $display("tie %0d %0.1f", code, t);
    code = $sscanf("10.347", "%t", t); $display("up %0d %0.1f", code, t);
    code = $sscanf("10.342", "%t", t); $display("down %0d %0.1f", code, t);
  end
endmodule
