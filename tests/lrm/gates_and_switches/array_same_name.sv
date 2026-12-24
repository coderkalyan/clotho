// 28.3.5: one instance identifier has only one range.
module top;
  wire [7:0] o;
  logic [7:0] a, b;
  nand t_nand [0:3] (o[7:4], a[7:4], b[7:4]), t_nand [4:7] (o[3:0], a[3:0], b[3:0]);
endmodule
