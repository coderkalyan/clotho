// 26.3 example 4: only the wildcard import that precedes the call is considered.
package p;
  function int f();
    return 1;
  endfunction
endpackage

package p2;
  function int f();
    return 2;
  endfunction
endpackage

module top;
  import p::*;
  if (1) begin : b
    initial $display("f %0d", f());
  end
  import p2::*;
endmodule
