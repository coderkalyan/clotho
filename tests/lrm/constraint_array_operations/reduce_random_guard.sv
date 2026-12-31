// A reduction can be the consequence of a random condition or the condition itself. Both sides
// are solved together, and a false condition leaves the other side free (18.5.5, 18.5.7.2).
module t;
  class C;
    rand bit a[3], e[3];
    rand bit on, flag;
    constraint consequence { on -> a.sum() with (int'(item)) == 3; }
    constraint condition { (e.sum() with (int'(item)) == 2) -> flag == 1; }
  endclass

  C c;
  bit failed;
  bit on_three, on_other, off_three, off_other;
  bit two_set, two_clear, other_set, other_clear;
  int sum_a, sum_e;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      sum_a = int'(c.a[0]) + int'(c.a[1]) + int'(c.a[2]);
      sum_e = int'(c.e[0]) + int'(c.e[1]) + int'(c.e[2]);
      if (c.on) begin
        if (sum_a == 3) on_three = 1; else on_other = 1;
      end else begin
        if (sum_a == 3) off_three = 1; else off_other = 1;
      end
      if (sum_e == 2) begin
        if (c.flag) two_set = 1; else two_clear = 1;
      end else begin
        if (c.flag) other_set = 1; else other_clear = 1;
      end
    end
    $display("failed: %0d", failed);
    $display("on: sum 3 %0d, other sum %0d", on_three, on_other);
    $display("off: sum 3 %0d, other sum %0d", off_three, off_other);
    $display("sum 2: flag set %0d, clear %0d", two_set, two_clear);
    $display("other sum: flag set %0d, clear %0d", other_set, other_clear);
  end
endmodule
