// In a foreach, each iteration reduces the row its loop variable selects (18.5.7.1, 18.5.7.2).
module t;
  class C;
    rand bit [1:0] m[3][2];
    constraint c { foreach (m[i]) m[i].sum() with (int'(item)) == i + 1; }
  endclass

  C c;
  bit failed;
  bit [2:0] wrong;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 3; i++)
        if (int'(c.m[i][0]) + int'(c.m[i][1]) != i + 1) wrong[i] = 1;
    end
    $display("failed: %0d", failed);
    for (int i = 0; i < 3; i++) $display("row %0d wrong: %0d", i, wrong[i]);
  end
endmodule
