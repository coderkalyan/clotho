// A size can be an operand of any expression. The sizes below 10 with the
// remainder 1 are 1, 4 and 7.
module top;
  class C;
    rand bit [7:0] d[];
    constraint c { d.size() % 3 == 1; d.size() < 10; }
  endclass

  C c;
  bit [10:0] sizes;  // bit 10 is set for all sizes above 9
  int fails;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.d.size() < 10) sizes[c.d.size()] = 1;
      else sizes[10] = 1;
    end
    $display("fails=%0d sizes=%b", fails, sizes);
  end
endmodule
