// With an instance as argument, $timeunit and $timeprecision describe that
// instance.
`timescale 1ns / 1ps
module leaf;
endmodule

`timescale 10us / 1us
module middle;
  leaf c1();
endmodule

`timescale 1ms / 100us
module top;
  middle b();
  initial begin
    $display("%0d %0d", $timeunit(b), $timeprecision(b));
    $display("%0d %0d", $timeunit(b.c1), $timeprecision(b.c1));
  end
endmodule
