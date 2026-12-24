// 26.6: without an export, a wildcard import of a package does not pass on what it imported.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::*;
  function int get();
    return x;
  endfunction
endpackage

module top;
  import p2::*;
  initial $display("x %0d", x);
endmodule
