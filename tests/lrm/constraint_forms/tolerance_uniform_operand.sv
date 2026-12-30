// A random tolerance and the value are solved together, and every legal combination is
// equally likely (18.5.9). Tolerances 0, 1 and 2 allow 1, 3 and 5 values.
module t;
  class C;
    rand bit [3:0] x;
    rand bit [1:0] b;
    constraint tolerance { b inside {[0:2]}; }
    constraint c { x inside {[8 +/- b]}; }
  endclass

  C c;
  int count[3][5];
  bit failed, skewed;

  initial begin
    c = new;
    repeat (9000) begin
      if (c.randomize() != 1 || c.b > 2 || c.x < 6 || c.x > 10) failed = 1;
      else count[c.b][c.x - 6]++;
    end
    for (int b = 0; b < 3; b++)
      for (int i = 0; i < 5; i++)
        if (i >= 2 - b && i <= 2 + b) begin
          if (count[b][i] <= 800 || count[b][i] >= 1200) skewed = 1;
        end
        else if (count[b][i] != 0) failed = 1;
    $display("failed: %0d", failed);
    if (skewed) $display("uniform: wrong");
    else $display("uniform: ok");
  end
endmodule
