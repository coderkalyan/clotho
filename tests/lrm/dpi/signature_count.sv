// 35.5.4: declarations of one c_identifier shall have as many arguments, defaults or not.
module t;
  import "DPI-C" shared = function void imp_a(input int a);
  import "DPI-C" shared = function void imp_b(input int a, input int b = 0);
  initial $display("illegal");
endmodule
