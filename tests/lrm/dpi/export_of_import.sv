// 35.2.1, 35.4, 35.7: an import defines a function, which can be exported under another
// linkage name. abs is a C library function, so the import resolves without extra code.
module t;
  import "DPI-C" function int abs(input int a);
  export "DPI-C" abs_again = function abs;
  initial $display("export of an import accepted");
endmodule
