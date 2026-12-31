// Each iteration makes its own soft constraint. A hard constraint on one element discards only the
// one of that iteration (18.5.13, 18.5.13.1).
module t;
  class C;
    rand bit [3:0] a[3];
    constraint c {
      foreach (a[i]) soft a[i] == i + 1;
      a[1] == 0;
    }
  endclass

  C c;
  bit failed, wrong_hard, wrong_soft;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[1] != 0) wrong_hard = 1;
      if (c.a[0] != 1 || c.a[2] != 3) wrong_soft = 1;
    end
    verdict("calls", !failed);
    verdict("contradicted element", !wrong_hard);
    verdict("other elements", !wrong_soft);
  end
endmodule
