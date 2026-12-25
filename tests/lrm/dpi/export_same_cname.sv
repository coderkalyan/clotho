// 35.4, 35.7: two exports of a scope cannot share a c_identifier, implicit or explicit.
module t;
  function int f(int a); return a; endfunction
  function int g(int a); return a + 1; endfunction
  export "DPI-C" function f;
  export "DPI-C" f = function g;
  initial $display("illegal");
endmodule
