// size can be called without parentheses; the guard is true for k = 0 to 2.
module top;
  class C;
    rand bit [2:0] x;
    bit d[];
    constraint c { foreach (d[k]) (k < d.size - 1) -> x != k; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.d = new[4];
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
