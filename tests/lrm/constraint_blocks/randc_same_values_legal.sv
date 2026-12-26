// A change that leaves the same values legal does not start a new cycle (18.4.2; question 4 of
// constraint-linked-randc).
module t;
  class C;
    randc bit [1:0] x;
    int limit;
    constraint c { x < limit; }
  endclass

  C c;
  int failures;
  bit incomplete;
  bit [3:0] seen;

  initial begin
    repeat (100) begin
      c = new;
      seen = 0;
      for (int i = 4; i < 8; i++) begin
        c.limit = i;
        if (c.randomize() != 1) failures++;
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
