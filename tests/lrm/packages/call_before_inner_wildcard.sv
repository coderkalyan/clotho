// 26.3 example 3: a call does not see a wildcard import after it, but sees a later outer function.
package p;
  function int f();
    return 1;
  endfunction
endpackage

module top;
  if (1) begin : b
    initial $display("f %0d", f());
    import p::*;
  end
  function int f();
    return 2;
  endfunction
endmodule
