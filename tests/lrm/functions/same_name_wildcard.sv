// 13.4.1, 26.3: a wildcard import is not an explicit one, so an object may have
// the name of a function it could have imported.
package p;
  function int f();
    return 1;
  endfunction
endpackage

module top;
  import p::*;
  int f;

  initial begin
    f = 2;
    $display("%0d %0d", f, p::f());
  end
endmodule
