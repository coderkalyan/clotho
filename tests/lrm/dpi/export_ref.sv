// 35.7, H.8.2: a function with a ref argument cannot be exported.
module t;
  function automatic void f(ref int x); endfunction export "DPI-C" function f;
  initial $display("illegal");
endmodule
