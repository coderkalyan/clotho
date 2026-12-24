// 6.12, 9.4.2, 11.3.1: a comparison of reals is a single bit and can have edges.
module top;
  real r;
  int  n;
  always @(posedge (r > 1.0)) n++;
  initial begin
    #1 r = 2.0;
    #1 r = 3.0;
    #1 r = 0.5;
    #1 r = 2.0;
    #1 $display("%0d", n);
  end
endmodule
