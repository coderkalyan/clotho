// 11.3.5, 11.4.7: && and -> skip their second operand only if the first is false, ||
// only if it is true. A skip ends with its own operator.
module t;
  logic zero = 1'b0, one = 1'b1, unk = 1'bx, r;
  int calls;
  function automatic logic f(input logic v);
    calls++;
    return v;
  endfunction
  initial begin
    calls = 0; r = zero && f(1'b1);
    $display("0 && f(1): %b calls %0d", r, calls);
    calls = 0; r = one && f(1'b1);
    $display("1 && f(1): %b calls %0d", r, calls);
    calls = 0; r = unk && f(1'b0);
    $display("x && f(0): %b calls %0d", r, calls);
    calls = 0; r = one || f(1'b0);
    $display("1 || f(0): %b calls %0d", r, calls);
    calls = 0; r = zero || f(1'b1);
    $display("0 || f(1): %b calls %0d", r, calls);
    calls = 0; r = unk || f(1'b1);
    $display("x || f(1): %b calls %0d", r, calls);
    calls = 0; r = zero -> f(1'b0);
    $display("0 -> f(0): %b calls %0d", r, calls);
    calls = 0; r = one -> f(1'b0);
    $display("1 -> f(0): %b calls %0d", r, calls);
    calls = 0; r = unk -> f(1'b1);
    $display("x -> f(1): %b calls %0d", r, calls);
    calls = 0; r = zero && f(1'b1) || f(1'b1);
    $display("0 && f(1) || f(1): %b calls %0d", r, calls);
  end
endmodule
