// 35.7: an export names the function; it does not repeat its prototype.
module t;
  function int f(int a); return a; endfunction
  export "DPI-C" function int f(int a);
  initial $display("illegal");
endmodule
