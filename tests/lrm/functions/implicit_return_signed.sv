// 13.4: an implicit return type takes its signedness from the declaration, and
// is unsigned without one.
module top;
  int i;

  function signed [3:0] s(input [3:0] a);
    return a;
  endfunction

  function [3:0] u(input [3:0] a);
    return a;
  endfunction

  initial begin
    i = s(4'hF);
    $display("signed %0d", i);
    i = u(4'hF);
    $display("unsigned %0d", i);
  end
endmodule
