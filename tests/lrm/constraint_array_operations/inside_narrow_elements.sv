// Array elements narrower than the left side of inside are extended for the comparison, with
// their sign when both sides are signed (11.4.13, 11.4.6, 11.8.2).
module t;
  class C;
    rand byte x;
    bit signed [3:0] s[2] = '{-1, 2};
    constraint c { x inside {s}; }
  endclass

  C c;
  bit failed, minus_one, two, other;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x == -1) minus_one = 1;
      else if (c.x == 2) two = 1;
      else other = 1;
    end
    $display("failed: %0d", failed);
    $display("-1: %0d, 2: %0d, other: %0d", minus_one, two, other);
  end
endmodule
