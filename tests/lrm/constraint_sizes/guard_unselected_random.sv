// With en = 0 the conditional operator returns the constant 0 and does not evaluate
// the operand with x. The guard is false for every x, so the size is not
// constrained and the queue keeps its two elements.
module top;
  class C;
    bit en;
    rand bit [4:0] x;
    rand bit [7:0] q[$:7];
    constraint c { if (en ? x < 16 : 1'b0) q.size() == 4; }
  endclass

  C c;
  bit low, high;
  int fails, resized, wrong;

  initial begin
    c = new;
    c.q = {1, 2};
    repeat (100) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() != 2) resized++;
      if (c.x < 16) low = 1;
      else high = 1;
    end
    $display("fails=%0d resized=%0d low=%0d high=%0d", fails, resized, low, high);
    // With en = 1 the conditional operator returns x < 16 (Figure 18-3): the constraint holds where
    // x < 16, one solution in ten of (x, size).
    c.en = 1;
    low = 0;
    high = 0;
    resized = 0;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      if (c.x < 16) begin
        low = 1;
        if (c.q.size() != 4) wrong++;
      end else begin
        high = 1;
        if (c.q.size() != 4) resized = 1;
      end
    end
    $display("fails=%0d wrong=%0d resized=%0d low=%0d high=%0d", fails, wrong, resized, low, high);
  end
endmodule
