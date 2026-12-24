// 26.2: the $unit prefix does not let a package refer to the compilation-unit scope.
int limit = 4;

package p;
  function int f();
    return $unit::limit;
  endfunction
endpackage

module top;
  initial $display("limit %0d", $unit::limit);
endmodule
