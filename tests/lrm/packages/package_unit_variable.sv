// 26.2: a package does not refer to an item of the compilation-unit scope.
int limit = 4;

package p;
  function int f();
    return limit;
  endfunction
endpackage

module top;
  initial $display("limit %0d", limit);
endmodule
