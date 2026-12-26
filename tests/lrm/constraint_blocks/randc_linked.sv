// Two randc variables that a constraint links are solved together. No call fails, and no cycle is
// cut short while unused values of both fit: the first three calls repeat no value (18.4.2;
// question 1 of constraint-linked-randc).
module t;
  class C;
    randc bit [1:0] x, y;
    constraint c { x != y; }
  endclass

  C c;
  int failures;
  bit equal, repeated;
  bit [3:0] seen_x, seen_y;

  initial begin
    repeat (300) begin
      c = new;
      seen_x = 0;
      seen_y = 0;
      repeat (3) begin
        if (c.randomize() != 1) failures++;
        if (c.x == c.y) equal = 1;
        seen_x[c.x] = 1;
        seen_y[c.y] = 1;
      end
      if ($countones(seen_x) != 3 || $countones(seen_y) != 3) repeated = 1;
      repeat (5) begin
        if (c.randomize() != 1) failures++;
        if (c.x == c.y) equal = 1;
      end
    end
    $display("failures: %0d", failures);
    $display("constraint: %s", equal ? "wrong" : "ok");
    $display("first three calls: %s", repeated ? "wrong" : "ok");
  end
endmodule
