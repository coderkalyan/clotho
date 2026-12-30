// A selected element keeps the sign of its type: a[0] < -1 and a[1] < 0.
module top;
  class C;
    rand bit signed [2:0] a[2];
    constraint c { foreach (a[i]) a[i] < i - 1; }
  endclass

  C c;
  bit [7:0] seen[2];  // bit n is the value n - 4
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.a[i] + 4] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("a[%0d] seen=%b", i, seen[i]);
  end
endmodule
