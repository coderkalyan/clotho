// 35.4: the rule for linkage names is about characters, so a C keyword is accepted.
module t;
  import "DPI-C" \int = function void imp_a();
  initial $display("C keyword accepted");
endmodule
