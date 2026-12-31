// Soft constraints of three iterations contradict each other only together with the hard ones. The
// one of the first iteration has the lowest priority and is discarded (18.5.13, 18.5.13.1).
module t;
  class C;
    rand bit [3:0] a[4];
    constraint c {
      foreach (a[i]) if (i > 0) soft a[i] == a[i - 1] + 1;
      a[0] == 5;
      a[3] == 3;
    }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // The last iteration makes a[2] 2, the one before it makes a[1] 1, and 1 == 5 + 1 is discarded.
  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] != 5 || c.a[1] != 1 || c.a[2] != 2 || c.a[3] != 3) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("elements", !wrong);
  end
endmodule
