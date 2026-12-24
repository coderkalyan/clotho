// 26.2: a package has no hierarchical reference to an identifier outside it.
package p;
  function int made();
    return top.calls;
  endfunction
endpackage

module top;
  int calls = 3;
  initial $display("calls %0d", calls);
endmodule
