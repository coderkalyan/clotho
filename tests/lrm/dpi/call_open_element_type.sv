// 35.5.6.1, 7.7: an open array relaxes only the range; the element type shall still match.
module t;
  import "DPI-C" function void imp_a(input logic [7:0] a []);
  bit [7:0] b [4];
  initial imp_a(b);
endmodule
