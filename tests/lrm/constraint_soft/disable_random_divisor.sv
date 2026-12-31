// The condition of a disable soft is a condition like any other. Values with which it cannot be
// evaluated, here b at 0, are no solution (18.3, 11.4.3, 18.5.12; ruling: question 3 of disable-soft).
module t;
  class C;
    rand bit [1:0] x, a, b;
    constraint s { soft x == 1; }
    constraint d { if (a / b == 1) disable soft x; }
  endclass

  C c;
  bit failed, zero, wrong_false;
  bit [3:0] seen_true;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // Of the 24 solutions, 16 have a true condition: (a, b) is (1, 1), (2, 2), (3, 2) or (3, 3).
  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.b == 0) zero = 1;
      else if (c.a / c.b == 1) seen_true[c.x] = 1;
      else if (c.x != 1) wrong_false = 1;
    end
    verdict("calls", !failed);
    verdict("divisor", !zero);
    verdict("condition false", !wrong_false);
    verdict("condition true", seen_true == 4'b1111);
  end
endmodule
