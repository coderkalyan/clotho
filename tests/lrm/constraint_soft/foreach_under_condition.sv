// A state condition in front of a foreach is a guard for the soft constraints of all its iterations
// (18.5.13, 18.5.12, 18.5.6).
module t;
  class C;
    rand bit [1:0] a[2];
    bit g;
    constraint c { if (g) foreach (a[i]) soft a[i] == 1; }
  endclass

  C c;
  bit failed, wrong_true;
  bit [3:0] seen[2];

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      c.g = 1;
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] != 1 || c.a[1] != 1) wrong_true = 1;
      c.g = 0;
      if (c.randomize() != 1) failed = 1;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    verdict("calls", !failed);
    verdict("condition true", !wrong_true);
    verdict("condition false", seen[0] == 4'b1111 && seen[1] == 4'b1111);
  end
endmodule
