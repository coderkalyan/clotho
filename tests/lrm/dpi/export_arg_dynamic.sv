// 35.5.6, 35.5.6.1: an exported function cannot have an unsized array as an argument.
module t;
  function void f(input int d []); endfunction export "DPI-C" function f;
  initial $display("illegal");
endmodule
