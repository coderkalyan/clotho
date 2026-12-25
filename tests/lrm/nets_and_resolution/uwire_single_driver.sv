// 6.6.2: a uwire takes one driver for each bit; different bits may have different drivers.
module top;
  uwire a = 1'b1;
  uwire [3:0] u;
  assign u[1:0] = 2'b01;
  assign u[3:2] = 2'b1z;
  initial #1 $display("%b %b", a, u);
endmodule
