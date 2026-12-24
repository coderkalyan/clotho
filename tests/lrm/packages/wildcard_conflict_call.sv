// 26.3: a call that matches two wildcard imports is illegal.
package p;
  function int f();
    return 1;
  endfunction
endpackage

package q;
  function int f();
    return 2;
  endfunction
endpackage

module top;
  import p::*;
  import q::*;
  initial $display("f %0d", f());
endmodule
