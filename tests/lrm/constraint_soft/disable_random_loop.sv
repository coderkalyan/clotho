// In a foreach each disable soft has the random condition of its own iteration, and discards the soft
// constraint on its element only where that is true (18.5.13.2, 18.5.7.1; ruling: question 1 of
// soft-details and of disable-soft).
module t;
  class C;
    rand bit g[2];
    rand bit [1:0] a[2];
    constraint c {
      foreach (a[i]) soft a[i] == 1;
      foreach (a[i]) if (g[i]) disable soft a[i];
    }
  endclass

  C c;
  bit failed;
  bit [3:0] seen[2][2];

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // Each pair (g[i], a[i]) has five solutions.
  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 2; i++) seen[i][c.g[i]][c.a[i]] = 1;
    end
    verdict("calls", !failed);
    verdict("conditions false", seen[0][0] == 4'b0010 && seen[1][0] == 4'b0010);
    verdict("conditions true", seen[0][1] == 4'b1111 && seen[1][1] == 4'b1111);
  end
endmodule
