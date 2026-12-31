// A false condition on the loop variable eliminates the soft constraint that would read past the end
// of the array, so there is nothing to discard or to warn about (18.5.12, 18.5.7.1).
module t;
  class C;
    rand bit [3:0] a[3];
    bit [3:0] m[3];
    constraint c { foreach (m[i]) if (i < 2) soft a[i] == m[i + 1]; }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.m = '{5, 6, 7};
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] != 6 || c.a[1] != 7) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("elements", !wrong);
  end
endmodule
