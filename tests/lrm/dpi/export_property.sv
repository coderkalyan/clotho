// 35.7: an export takes no property; exports are always context functions.
module t;
  function int f(int a); return a; endfunction
  export "DPI-C" context function f;
  initial $display("illegal");
endmodule
