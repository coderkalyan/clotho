// 35.2.1, 35.7, 26.2: imports and exports in a package.
package p;
  import "DPI-C" function void imp_pkg(input int a);
  export "DPI-C" function exp_pkg;
  function int exp_pkg(int a); return a + 5; endfunction
endpackage

module t;
  import p::*;
  initial $display("%0d %0d", p::exp_pkg(1), exp_pkg(2));
endmodule
