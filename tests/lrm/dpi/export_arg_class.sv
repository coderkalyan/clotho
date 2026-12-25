// 35.7: a function with an argument type that an import could not have cannot be exported.
module t;
  class C;
    int x;
  endclass
  function void f(input C c); endfunction export "DPI-C" function f;
  initial $display("illegal");
endmodule
