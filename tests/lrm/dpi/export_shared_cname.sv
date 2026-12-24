// 35.4: exports in different scopes can share a c_identifier if their signatures agree.
package p;
  export "DPI-C" shared = function f;
  function int f(int a); return a + 1; endfunction
endpackage

module t;
  export "DPI-C" shared = function g;
  function int g(int other = 4); return other * 10; endfunction
  initial $display("f=%0d g=%0d", p::f(1), g());
endmodule
