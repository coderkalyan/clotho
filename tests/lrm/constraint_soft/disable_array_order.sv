// disable soft on a whole array discards the soft constraints of the foreach before it. Those of the
// foreach after it have a higher priority and stay (18.5.13.2, 18.5.13.1; ruling: question 3 of
// soft-details).
module t;
  class C;
    rand bit [1:0] a[2];
    constraint c {
      foreach (a[i]) soft a[i] != 0;
      disable soft a;
      foreach (a[i]) soft a[i] != 3;
    }
  endclass

  C c;
  bit failed;
  bit [3:0] seen[2];

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    verdict("calls", !failed);
    verdict("a[0]", seen[0] == 4'b0111);
    verdict("a[1]", seen[1] == 4'b0111);
  end
endmodule
