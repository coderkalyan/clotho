// 8.9, 13.4.1: a static property can be read through the handle a function
// returns. The function is still called, once (11.3.5).
module top;
  int calls;

  class C;
    static int n = 7;
  endclass

  function automatic C pick();
    C c;
    c = new;
    calls = calls + 1;
    return c;
  endfunction

  int r;
  initial begin
    r = pick().n;
    $display("property %0d", r);
    $display("calls %0d", calls);
  end
endmodule
