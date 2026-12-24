// 28.3, 28.3.6: a concatenation of nets is a legal output and is split from its LSB.
module top;
  logic [2:0] i = 3'b110;
  wire [1:0] hi;
  wire lo;
  buf g [2:0] ({lo, hi}, i);
  initial #1 $display("lo=%b hi=%b", lo, hi);
endmodule
