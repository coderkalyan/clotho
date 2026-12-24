// 35.5.6, 35.5.6.1: an open array can have string elements.
module t;
  import "DPI-C" function void imp_strings(input string a []);
  initial $display("open array of strings accepted");
endmodule
