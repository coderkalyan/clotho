// 10.8: a nonblocking assignment converts to the type of its target.
module top;
  int       i;
  real      r;
  bit [3:0] b;
  initial begin
    i <= 2.5;
    r <= 7;
    b <= 4'b1x0z;
    #1 $display("%0d %.2f %b", i, r / 2, b);
  end
endmodule
