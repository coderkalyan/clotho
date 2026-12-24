// 35.4: one linkage name cannot be both imported and exported, even with one signature.
module t;
  import "DPI-C" shared = function int imp_a(input int a);
  function int f(input int a); return a; endfunction
  export "DPI-C" shared = function f;
  initial $display("illegal");
endmodule
