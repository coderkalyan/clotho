// 8.5, 13.4.1: a parameter can be read through the handle a function returns.
// The function is still called, once (11.3.5).
class C;
  localparam int P = 6;
endclass

module top;
  C c;
  int calls;

  function automatic C pick();
    calls = calls + 1;
    return c;
  endfunction

  int whole;
  initial begin
    c = new;
    whole = pick().P;
    $display("whole %0d, calls %0d", whole, calls);
  end
endmodule
