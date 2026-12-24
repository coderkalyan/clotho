// 35.5.4: only a formal name separates packed from unpacked dimensions.
module t;
  import "DPI-C" shared = function void imp_a(input bit [7:0][3:0]);
  import "DPI-C" shared = function void imp_b(input bit [7:0] x [3:0]);
  initial $display("illegal");
endmodule
