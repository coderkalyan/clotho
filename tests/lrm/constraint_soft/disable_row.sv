// disable soft on a row of an array with two dimensions discards the soft constraints on all
// elements of that row and no others (18.5.13.2; ruling: question 3 of soft-details).
module t;
  class C;
    rand bit [1:0] a[2][2];
    constraint c {
      foreach (a[i, j]) soft a[i][j] == 1;
      disable soft a[1];
    }
  endclass

  C c;
  bit failed, wrong_kept;
  bit [3:0] seen_10, seen_11;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen_10[c.a[1][0]] = 1;
      seen_11[c.a[1][1]] = 1;
      if (c.a[0][0] != 1 || c.a[0][1] != 1) wrong_kept = 1;
    end
    verdict("calls", !failed);
    verdict("row", seen_10 == 4'b1111 && seen_11 == 4'b1111);
    verdict("other row", !wrong_kept);
  end
endmodule
