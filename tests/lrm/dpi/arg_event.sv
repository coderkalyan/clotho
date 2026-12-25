// 35.5.6: only the listed types are permitted; event is not among them.
module t;
  import "DPI-C" function void imp_a(input event e);
  initial $display("illegal");
endmodule
