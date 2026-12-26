// A value that fits no value of the other randc variable (x of 3, y of 0) is passed over. It makes
// no call fail. After any first pair, unused values of both still fit for the second call (18.4.2;
// question 2 of constraint-linked-randc).
module t;
  class C;
    randc bit [1:0] x, y;
    constraint c { x < y; }
  endclass

  C c;
  int failures;
  bit wrong, repeated;
  bit [1:0] first_x, first_y;

  initial begin
    repeat (300) begin
      c = new;
      if (c.randomize() != 1) failures++;
      if (c.x >= c.y) wrong = 1;
      first_x = c.x;
      first_y = c.y;
      if (c.randomize() != 1) failures++;
      if (c.x >= c.y) wrong = 1;
      if (c.x == first_x || c.y == first_y) repeated = 1;
      repeat (6) begin
        if (c.randomize() != 1) failures++;
        if (c.x >= c.y) wrong = 1;
      end
    end
    $display("failures: %0d", failures);
    $display("constraint: %s", wrong ? "wrong" : "ok");
    $display("second call: %s", repeated ? "wrong" : "ok");
  end
endmodule
