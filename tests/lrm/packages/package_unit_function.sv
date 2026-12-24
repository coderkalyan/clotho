// 26.2: a package does not call a function of the compilation-unit scope.
function int limit();
  return 4;
endfunction

package p;
  function int f();
    return limit();
  endfunction
endpackage

module top;
  initial $display("limit %0d", limit());
endmodule
