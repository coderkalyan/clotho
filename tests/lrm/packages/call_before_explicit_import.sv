// 26.3: a call searches the explicit imports to the end of its scope before the outer scope.
package p;
  function int f();
    return 1;
  endfunction
endpackage

function int f();
  return 2;
endfunction

module top;
  initial $display("f %0d", f());
  import p::f;
endmodule
