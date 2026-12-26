// A cycle starts again when other values become legal: by a new value of a state variable, and by
// an inline constraint, in that call and in the next one (18.4.2, 18.10; question 4 of
// constraint-linked-randc).
module t;
  class C;
    randc bit [1:0] x;
    int limit = 4;
    constraint c { x < limit; }
  endclass

  C c;
  int ret, failures;
  bit state_wrong, inline_wrong;
  bit [3:0] seen;

  initial begin
    repeat (100) begin
      c = new;
      if (c.randomize() != 1) failures++;
      c.limit = 3;
      seen = 0;
      repeat (3) begin
        if (c.randomize() != 1) failures++;
        seen[c.x] = 1;
      end
      if (seen != 4'b0111) state_wrong = 1;

      c = new;
      ret = c.randomize() with { x < 2; };
      if (ret != 1) failures++;
      seen = 0;
      repeat (4) begin
        if (c.randomize() != 1) failures++;
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) inline_wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("new cycle after a state change: %s", state_wrong ? "wrong" : "ok");
    $display("new cycle after an inline constraint: %s", inline_wrong ? "wrong" : "ok");
  end
endmodule
