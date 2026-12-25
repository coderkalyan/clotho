// 10.4.2, 13.5.2, 23.3.3: instances whose ref ports are bound to variables that other code
// writes in different ways each update their own variable, in order.
module ff(input logic clk, input logic [7:0] d, ref logic [7:0] q);
  always @(posedge clk) q <= d;
endmodule

module top;
  logic clk = 0;
  logic [7:0] d = 8'h10, a = 0, b = 0, c = 0, e = 0;
  int i = 0;
  ff u1 (clk, d, a);
  ff u2 (clk, d, b);
  ff u3 (clk, d, c);
  ff u4 (clk, d, e);

  initial begin
    e <= #2 8'hee;
    #1 a[i] <= 1'b1;
    c <= @(posedge clk) 8'hcc;
    #1 clk = 1;
    #1 $display("%h %h %h %h", a, b, c, e);
  end
endmodule
