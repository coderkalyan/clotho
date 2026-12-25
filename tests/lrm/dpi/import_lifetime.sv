// 35.5.4: the prototype of an import has no lifetime.
module t;
  import "DPI-C" function automatic int imp_auto(input int a);
  initial $display("illegal");
endmodule
