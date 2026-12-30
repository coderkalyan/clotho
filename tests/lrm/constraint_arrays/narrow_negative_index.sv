// The 3-bit signed index -1 is valid in the range -2 to 1. Without its sign it
// would be 7, which is not.
module top;
  class C;
    rand bit [1:0] a[-2:1];
    bit signed [2:0] k = -1;
    constraint c { a[k] == 3; }
  endclass

  C c;
  bit [3:0] seen[-2:1];
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("a[%0d] seen=%b", i, seen[i]);
  end
endmodule
