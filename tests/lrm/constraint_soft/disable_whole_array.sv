// disable soft on an array without an index discards the soft constraints on all its elements, and
// none on another array (18.5.13.2; ruling: question 3 of soft-details).
module t;
  class C;
    rand bit [1:0] a[3], b[3];
    constraint c {
      foreach (a[i]) soft a[i] == 1;
      foreach (b[i]) soft b[i] == 2;
      disable soft a;
    }
  endclass

  C c;
  bit failed, wrong_kept;
  bit [3:0] seen[3];

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      foreach (seen[i]) begin
        seen[i][c.a[i]] = 1;
        if (c.b[i] != 2) wrong_kept = 1;
      end
    end
    verdict("calls", !failed);
    verdict("array", seen[0] == 4'b1111 && seen[1] == 4'b1111 && seen[2] == 4'b1111);
    verdict("other array", !wrong_kept);
  end
endmodule
