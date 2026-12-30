// In a disjunction, a true operand hides an error in the other (LRM 18.5.12, Figure 18-3). With
// y == 0, x == 1 is true, so the error of 4'd8 / y is hidden and x == 1 is the only solution. The
// same set written as an inside (inside_error_random_divisor) is an error for y == 0.
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c { y == 0; (x == 1 || x == 4'd8 / y); }
  endclass

  C c;
  int bad;

  initial begin
    c = new;
    repeat (50) begin
      if (c.randomize() != 1 || c.x != 1 || c.y != 0) bad++;
    end
    $display("bad: %0d", bad);
  end
endmodule
