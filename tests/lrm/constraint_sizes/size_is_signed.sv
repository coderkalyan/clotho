// size() returns a signed int, so size() - 3 is negative for the sizes 0 to 2. If
// it were unsigned, no size would satisfy the constraint.
module top;
  class C;
    rand bit [7:0] d[];
    constraint c { d.size() - 3 < 0; }
  endclass

  C c;
  bit [3:0] sizes;  // bit 3 is set for all sizes above 2
  int fails;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.d.size() < 3) sizes[c.d.size()] = 1;
      else sizes[3] = 1;
    end
    $display("fails=%0d sizes=%b", fails, sizes);
  end
endmodule
