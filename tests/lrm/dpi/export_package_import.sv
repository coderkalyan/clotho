// 35.7: a function imported from a package is not defined in the importing scope.
package p;
  function int f(int a);
    return a;
  endfunction
endpackage

module t;
  import p::f;
  export "DPI-C" function f;
  initial $display("illegal");
endmodule
