// Under a constraint the cycle has the values that satisfy it. When none of them is left, a new
// cycle starts and the call does not fail (18.4.2).
module t;
  class C;
    randc bit [2:0] x;
    constraint c { x inside {1, 3, 6}; }
  endclass

  C c;
  int failures;
  bit incomplete;
  bit [7:0] seen;

  initial begin
    c = new;
    repeat (100) begin
      seen = 0;
      repeat (3) begin
        if (c.randomize() != 1) failures++;
        seen[c.x] = 1;
      end
      if (seen != 8'b0100_1010) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
