// In nested foreach constraints the iteration of the outer one counts first: all of its iteration 1,
// the inner foreach included, is above all of its iteration 0 (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x;
    bit a[2], b[2];
    constraint c {
      foreach (a[i]) {
        foreach (b[j]) if (i == 0 || j == 0) soft x == 4 * i + j;
        if (i == 0) soft x == 15;
      }
    }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // From low to high: 0, 1, 15, 4.
  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 4) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
