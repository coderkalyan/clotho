// The second loop variable iterates over the packed dimension [5:3].
// Bit 5 of v[0] and bit 3 of v[1] are set.
module top;
  class C;
    rand bit [2:0] x;
    bit [5:3] v[2] = '{3'b100, 3'b001};
    constraint c { foreach (v[i, b]) v[i][b] -> x != b; }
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
