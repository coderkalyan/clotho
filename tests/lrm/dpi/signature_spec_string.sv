// 35.4, 35.5.4: declarations of one c_identifier shall use the same dpi_spec_string.
module t;
  import "DPI-C" shared = function int imp_a(input int a);
  import "DPI" shared = function int imp_b(input int a);
  initial $display("illegal");
endmodule
