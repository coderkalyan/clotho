// 28.3.6: an input expression is evaluated at its own width, then split among the instances.
module top;
  logic [3:0] a = 4'd3, b = 4'd1;
  wire [3:0] o;
  buf g [3:0] (o, a + b);
  initial #1 $display("%b", o);
endmodule
