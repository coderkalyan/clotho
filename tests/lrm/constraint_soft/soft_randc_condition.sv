// A randc variable can be in the condition of a soft constraint, because the condition is not part of
// the soft constraint (18.5.13, 18.5.13.1; question 2 of randc-details).
module t;
  class C;
    randc bit [1:0] y;
    rand bit [3:0] x;
    constraint c { y == 0 -> soft x == 1; }
  endclass

  C c;
  int x_at_0;
  bit other;

  // y has each of its four values once in four calls (18.4.2), so it is 0 in 20 calls.
  initial begin
    c = new;
    x_at_0 = -1;
    repeat (80)
      if (c.randomize() == 1 && c.y == 0) begin
        x_at_0 = c.x;
        if (c.x != 1) other = 1;
      end
    $display("x=%0d if y is 0, other results: %0d", x_at_0, other);
  end
endmodule
