// An array with only a packed dimension is iterated bit by bit over [5:3].
// Bits 5 and 3 are set.
module top;
  class C;
    rand bit [2:0] x;
    bit [5:3] mask = 3'b101;
    constraint c { foreach (mask[b]) mask[b] -> x != b; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
