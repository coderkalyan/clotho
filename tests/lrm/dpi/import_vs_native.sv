// 35.2.1: an import defines a subroutine, so its name cannot be a function of the scope.
module t;
  function void same_name(input int a); endfunction
  import "DPI-C" other_linkage = function void same_name(input int a);
  initial $display("illegal");
endmodule
