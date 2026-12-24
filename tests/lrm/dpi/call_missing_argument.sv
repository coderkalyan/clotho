// 35.6, 13.5.3: only an argument with a default can be omitted from a call of an import.
module t;
  import "DPI-C" function void imp_a(input int a, input int b);
  initial imp_a(1);
endmodule
