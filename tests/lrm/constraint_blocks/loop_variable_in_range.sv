// The bounds of an inside range depend on the loop variable.
// The excluded ranges are [0:1] and [3:4].
module top;
  class C;
    rand bit [2:0] x;
    bit d[];
    constraint c { foreach (d[i]) !(x inside {[3 * i : 3 * i + 1]}); }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.d = new[2];
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
