// 13.4.1: return overrides the value assigned to the function name; without a
// return, that value is the result.
module top;
  function int f(bit b);
    f = 3;
    if (b) return 7;
  endfunction

  initial begin
    $display("%0d", f(1'b1));
    $display("%0d", f(1'b0));
  end
endmodule
