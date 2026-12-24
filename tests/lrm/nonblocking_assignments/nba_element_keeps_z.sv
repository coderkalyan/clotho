// 10.4.2, 6.3.1: a nonblocking assignment of z bits to an array element stores them as z.
module top;
  logic [7:0] m [0:1];
  logic clk = 0;

  always @(posedge clk) m[1] <= 8'bzz01zz10;

  initial begin
    #1 clk = 1;
    #1 $display("%b %b", m[0], m[1]);
  end
endmodule
