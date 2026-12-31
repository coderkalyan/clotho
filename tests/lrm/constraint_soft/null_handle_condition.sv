// A null handle in the condition in front of a soft constraint is outside the soft constraint. The
// condition is a guard that cannot be evaluated, so the call fails and changes nothing (18.5.12,
// 18.5.13, 18.6.3).
module t;
  class H;
    int v;
  endclass

  class C;
    rand bit [3:0] x;
    H h;
    constraint c { h.v == 1 -> soft x == 1; }
  endclass

  C c;
  bit succeeded, changed;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.x = 9;
    repeat (20) begin
      if (c.randomize() != 0) succeeded = 1;
      if (c.x != 9) changed = 1;
    end
    verdict("calls fail", !succeeded);
    verdict("x unchanged", !changed);
  end
endmodule
