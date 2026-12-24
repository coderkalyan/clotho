// 11.4.7: the first operand is always evaluated, even if a constant second operand
// already decides the result.
module t;
  logic r;
  int calls;
  function automatic logic f(input logic v);
    calls++;
    return v;
  endfunction
  initial begin
    calls = 0; r = f(1'b1) && 1'b0;
    $display("f(1) && 0: %b calls %0d", r, calls);
    calls = 0; r = f(1'b0) || 1'b1;
    $display("f(0) || 1: %b calls %0d", r, calls);
    calls = 0; r = f(1'b1) -> 1'b1;
    $display("f(1) -> 1: %b calls %0d", r, calls);
  end
endmodule
