// 28.3.6: terminals are matched from the LSB of each expression, not by bit index.
module top;
  logic [0:3] a = 4'b0011;
  wire [3:0] o;
  buf g [3:0] (o, a);
  initial #1 $display("o=%b o[0]=%b a[0]=%b", o, o[0], a[0]);
endmodule
