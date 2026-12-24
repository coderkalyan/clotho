// 11.5.1: every bit of a wide address counts; an address above 32 bits is out
// of bounds even when its low 32 bits are not.
module t;
  logic [7:0]  v = 8'hFF;
  logic [63:0] i = 64'h0000_0001_0000_0002;
  initial $display("%b", v[i]);
endmodule
