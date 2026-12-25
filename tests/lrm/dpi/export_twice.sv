// 35.7: a function can be exported only once, even under two linkage names.
module t;
  function int f(int a); return a; endfunction
  export "DPI-C" first_name = function f;
  export "DPI-C" second_name = function f;
  initial $display("illegal");
endmodule
