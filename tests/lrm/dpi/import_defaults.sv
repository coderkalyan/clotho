// 35.5.4, 13.5.3: an import can give default values, resolved in its own scope.
module t;
  int offset = 3;
  int last;
  import "DPI-C" function void imp_in(int a, int b = offset + 1, string s = "none");
  import "DPI-C" function void imp_out(output int o = last);
  import "DPI-C" task imp_task(input int n = 10, input int m);
  initial $display("defaults accepted, offset=%0d", offset);
endmodule
