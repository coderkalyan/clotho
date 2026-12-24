// 6.20.2, 6.12.1: '1, and a real given to a signed parameter, have no size: at least 32 bits.
module m;
  parameter P = 3'h4;
  parameter signed S = 8'hFF;
  task show();
    real r;
    $display("'1 %b %b", $bits(P) >= 32, &P);
    r = S / 2;
    $display("real %b %0d %f", $bits(S) >= 32, S, r);
  endtask
endmodule
module top;
  m #('1, -4.7) u();
  initial u.show();
endmodule
