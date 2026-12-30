// Both loops apply to the same elements. Four ascending values from 2 to 5 are
// 2, 3, 4 and 5.
module top;
  class C;
    rand bit [2:0] a[4];
    constraint c {
      foreach (a[i]) a[i] inside {[2:5]};
      foreach (a[i]) i > 0 -> a[i] > a[i - 1];
    }
  endclass

  C c;
  int fails, wrong;

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) fails++;
      foreach (c.a[i]) if (c.a[i] != i + 2) wrong++;
    end
    $display("fails=%0d wrong=%0d", fails, wrong);
  end
endmodule
