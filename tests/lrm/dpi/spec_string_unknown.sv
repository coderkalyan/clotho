// 35.5.4: the specification string is "DPI-C" or "DPI", nothing else.
module t;
  import "DPI-CPP" function void imp_a(input int a);
  initial $display("illegal");
endmodule
