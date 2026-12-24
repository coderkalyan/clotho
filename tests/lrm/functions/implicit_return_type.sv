// 13.4: a function declared without a return type returns a logic scalar.
module top;
  function f(input [7:0] a);
    f = a;
  endfunction

  initial begin
    $display("%b", f(8'b0000_0010));
    $display("%b", f(8'b0000_000x));
  end
endmodule
