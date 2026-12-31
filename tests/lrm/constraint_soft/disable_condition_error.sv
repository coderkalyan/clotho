// If the condition of a disable soft has only state variables and cannot be evaluated, the call fails
// and changes nothing (18.5.12, 18.3, 18.6.3; ruling: question 3 of disable-soft).
module t;
  class C;
    rand bit [3:0] x;
    int a, b;
    constraint s { soft x == 1; }
    constraint d { if (a / b == 1) disable soft x; }
  endclass

  C c;
  bit succeeded, changed;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.a = 1;
    c.b = 0;
    c.x = 9;
    repeat (20) begin
      if (c.randomize() != 0) succeeded = 1;
      if (c.x != 9) changed = 1;
    end
    verdict("calls fail", !succeeded);
    verdict("x unchanged", !changed);
  end
endmodule
