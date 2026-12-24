// 26.6: without an export, an explicit import does not reach what the package imported.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::x;
  function int get();
    return x;
  endfunction
endpackage

module top;
  import p2::x; initial $display("x %0d", x);
endmodule
