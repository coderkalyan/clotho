// Iteration order counts only within one foreach. Iteration 1 of an inline foreach is above
// iteration 3 of a foreach in the class (18.5.13.1, 18.7).
module t;
  class C;
    rand bit [3:0] x;
    bit m[4];
    constraint c { foreach (m[i]) soft x == 8 + i; }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      if ((c.randomize() with { foreach (m[i]) if (i < 2) soft x == i; }) != 1) failed = 1;
      if (c.x != 1) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
