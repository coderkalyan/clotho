// An inactive rand variable is a state variable. A constraint with it then has no other random
// variable than y, and selects the values of the cycle (18.4.2, 18.8).
module t;
  class C;
    randc bit [1:0] y;
    rand bit [1:0] x;
    constraint c { x > y; }
  endclass

  C c;
  int failures;
  bit incomplete;
  bit [3:0] seen;

  initial begin
    c = new;
    c.x = 2;
    c.x.rand_mode(0);
    repeat (50) begin
      seen = 0;
      repeat (2) begin
        if (c.randomize() != 1) failures++;
        seen[c.y] = 1;
      end
      if (seen != 4'b0011) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
