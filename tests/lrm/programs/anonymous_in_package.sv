// 24.6: an anonymous program in a package declares no scope of its own: its items
// are package items, and see the other items of the package.
package pk;
  int n = 2;
  program;
    function int f();
      return n * 10;
    endfunction
  endprogram
endpackage

module top;
endmodule

program p;
  import pk::*;
  initial $display("%0d %0d", f(), pk::f());
endprogram
