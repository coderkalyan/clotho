// 28.3.4: an array of instances needs an identifier.
module top;
  wire [3:0] o;
  logic [3:0] a, b;
  nand [3:0] (o, a, b);
endmodule
