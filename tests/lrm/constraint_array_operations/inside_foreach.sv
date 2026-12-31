// In a foreach, the loop variable selects both the element on the left of inside and the row
// that is its set (11.4.13, 18.5.7.1).
module t;
  class C;
    rand bit [2:0] a[3];
    bit [2:0] m[3][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};
    constraint c { foreach (a[i]) a[i] inside {m[i]}; }
  endclass

  C c;
  bit failed;
  bit [7:0] seen[3];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    $display("failed: %0d", failed);
    for (int i = 0; i < 3; i++) begin
      $write("a[%0d]:", i);
      for (int j = 0; j < 8; j++) if (seen[i][j]) $write(" %0d", j);
      $write("\n");
    end
  end
endmodule
