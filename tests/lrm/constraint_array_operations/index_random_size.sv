// A random index is limited to the size the array gets in the same call (18.4, and the ruling
// that an index outside the array is excluded).
module t;
  class C;
    rand bit [2:0] i;
    rand bit [1:0] d[];
    constraint size { d.size() inside {[1:3]}; }
    constraint c { d[i] != 2; }
  endclass

  C c;
  bit failed, outside, wrong;
  bit seen[4][3];

  initial begin
    c = new;
    c.d = new[6];
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.i >= c.d.size()) outside = 1;
      else begin
        if (c.d[c.i] == 2) wrong = 1;
        if (c.d.size() < 4) seen[c.d.size()][c.i] = 1;
      end
    end
    $display("failed: %0d", failed);
    $display("index outside: %0d", outside);
    $display("wrong element: %0d", wrong);
    for (int n = 1; n < 4; n++) begin
      $write("size %0d:", n);
      for (int j = 0; j < 3; j++) if (seen[n][j]) $write(" %0d", j);
      $write("\n");
    end
  end
endmodule
