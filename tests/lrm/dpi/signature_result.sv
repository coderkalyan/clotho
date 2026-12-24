// 35.5.4: declarations of one c_identifier shall have the same return type.
module t;
  import "DPI-C" shared = function int imp_a(input int a);
  import "DPI-C" shared = function void imp_b(input int a);
  initial $display("illegal");
endmodule
