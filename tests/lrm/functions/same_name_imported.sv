// 13.4.1: nor may an object where the function is explicitly imported. Both are
// on one line, as either may be reported.
package p;
  function int f();
    return 1;
  endfunction
endpackage

module top;
  import p::f; int f;

  initial $display("done");
endmodule
