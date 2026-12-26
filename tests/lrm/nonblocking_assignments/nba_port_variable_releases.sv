// 9.4.5, 10.4.2, 23.3.3: two instances drive different variables through their ports, and only
// one of the variables releases an update.
module by_output(input logic clk, output logic q);
  initial q = 0;
  always @(posedge clk) q <= ~q;
endmodule

module by_ref(input logic clk, ref logic q);
  always @(posedge clk) q <= ~q;
endmodule

module top;
  logic clk = 0, a, b, c = 0, d = 0;
  int x = 0, y = 0;
  by_output o0 (clk, a);
  by_output o1 (clk, b);
  by_ref r0 (clk, c);
  by_ref r1 (clk, d);

  initial begin
    #1 x <= @(posedge b) 1;
    y <= @(posedge c) 1;
    clk = 1;
    #1 $display("%0d %0d %b %b %b %b", x, y, a, b, c, d);
  end
endmodule
