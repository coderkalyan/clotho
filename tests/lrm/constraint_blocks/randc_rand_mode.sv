// While a randc variable is inactive it keeps its value and its cycle stands still. The cycle goes
// on when it is active again, and a value assigned meanwhile does not count as used (18.4.2, 18.8;
// ruling 1 of completion-details).
module t;
  class C;
    randc bit [1:0] x;
  endclass

  C c;
  int failures;
  bit incomplete, changed;
  bit [3:0] seen;

  initial begin
    repeat (100) begin
      c = new;
      seen = 0;
      repeat (2) begin
        if (c.randomize() != 1) failures++;
        seen[c.x] = 1;
      end
      c.x.rand_mode(0);
      c.x = 2;
      repeat (3) begin
        if (c.randomize() != 1) failures++;
        if (c.x != 2) changed = 1;
      end
      c.x.rand_mode(1);
      repeat (2) begin
        if (c.randomize() != 1) failures++;
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("value while inactive: %s", changed ? "wrong" : "ok");
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
