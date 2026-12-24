// 35.4, 35.5.4: exports sharing a c_identifier shall agree, in array bounds too.
package p;
  export "DPI-C" shared = function f;
  function int f(input int a [4]); return a[0]; endfunction
endpackage

module t;
  function int g(input int a [1:4]); return a[1]; endfunction export "DPI-C" shared = function g;
  initial $display("illegal");
endmodule
