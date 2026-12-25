module test;
  typedef union tagged packed { void Invalid; logic [3:0] Valid; } u_t;
  u_t v = tagged Valid 4'b1100;
  logic lx = 1'bx;
  int calls = 0;
  int r;
  logic [3:0] q;

  function bit f(bit result);
    calls = calls + 1;
    return result;
  endfunction

  initial begin
    if (v matches tagged Valid .n &&& lx) $display("if, match then x: taken %b", n);
    else $display("if, match then x: not taken");
    if (lx &&& f(1'b1)) $display("if, x then 1: taken");
    else $display("if, x then 1: not taken");
    $display("calls %0d", calls);
    r = lx &&& f(1'b0) ? 1 : 2;
    $display("conditional, x then 0: %0d", r);
    $display("calls %0d", calls);
    q = v matches tagged Valid .n &&& lx ? n : 4'b1010;
    $display("conditional, match then x: %b", q);
    q = lx &&& v matches tagged Valid .n ? n : 4'b1010;
    $display("conditional, x then match: %b", q);
  end
endmodule
