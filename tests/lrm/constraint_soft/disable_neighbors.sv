// disable soft on an element discards every soft constraint in which that element appears, on either
// side of the operator. Here two of three iterations refer to a[1] (18.5.13.2).
module t;
  class C;
    rand bit [1:0] a[4];
    constraint c {
      foreach (a[i]) if (i > 0) soft a[i] == a[i - 1];
      disable soft a[1];
    }
  endclass

  C c;
  bit failed, wrong_kept, differs_01, differs_12;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[1] != c.a[0]) differs_01 = 1;
      if (c.a[2] != c.a[1]) differs_12 = 1;
      if (c.a[3] != c.a[2]) wrong_kept = 1;
    end
    verdict("calls", !failed);
    verdict("a[1] on the left", differs_01);
    verdict("a[1] on the right", differs_12);
    verdict("without a[1]", !wrong_kept);
  end
endmodule
