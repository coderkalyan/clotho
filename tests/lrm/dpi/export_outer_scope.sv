// 35.7: an export shall be in the scope that defines the function, not in an inner one.
function int f(int a);
  return a;
endfunction

module t;
  export "DPI-C" function f;
  initial $display("illegal");
endmodule
