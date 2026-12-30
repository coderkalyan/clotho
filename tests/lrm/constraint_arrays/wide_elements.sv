// All bits of 64-bit elements are constrained, and all bits of the element that
// has no constraint are randomized.
module top;
  class C;
    rand bit [63:0] a[3];
    constraint c {
      a[0] == 64'h8000_0001_0000_0003;
      foreach (a[i]) i == 1 -> a[i] == a[i - 1] + 1;
    }
  endclass

  C c;
  bit [63:0] ones, zeros;
  int fails;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      ones |= c.a[2];
      zeros |= ~c.a[2];
    end
    $display("fails=%0d a[0]=%h a[1]=%h", fails, c.a[0], c.a[1]);
    $display("a[2] bits seen as 1: %h", ones);
    $display("a[2] bits seen as 0: %h", zeros);
  end
endmodule
