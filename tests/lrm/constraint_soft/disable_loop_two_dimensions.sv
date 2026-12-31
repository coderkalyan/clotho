// disable soft in a foreach discards the soft constraint on the element that its loop variables
// select, each in its own dimension: a[0][1], not a[1][0] (18.5.13.2, 18.5.7.1).
module t;
  class C;
    rand bit [1:0] a[2][2];
    constraint c {
      foreach (a[i, j]) soft a[i][j] == 1;
      foreach (a[i, j]) if (i < j) disable soft a[i][j];
    }
  endclass

  C c;
  bit failed, wrong_kept;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.a[0][1]] = 1;
      if (c.a[0][0] != 1 || c.a[1][0] != 1 || c.a[1][1] != 1) wrong_kept = 1;
    end
    verdict("calls", !failed);
    verdict("selected element", seen == 4'b1111);
    verdict("other elements", !wrong_kept);
  end
endmodule
