// The size of b is not constrained, so b[0] exists from the start and takes part
// when the size of a is chosen. Its range limits that size, and no call fails.
module top;
  class C;
    rand bit [3:0] b[];
    rand bit [7:0] a[];
    constraint range { b[0] inside {[1:3]}; }
    constraint sizes { a.size() == b[0]; }
  endclass

  C c;
  bit [4:0] sizes;  // bit 4 is set for all sizes above 3
  int fails, wrong_size;

  initial begin
    c = new;
    c.b = new[2];
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.b.size() != 2 || c.a.size() != c.b[0]) wrong_size++;
      if (c.a.size() < 4) sizes[c.a.size()] = 1;
      else sizes[4] = 1;
    end
    $display("fails=%0d wrong_size=%0d sizes=%b", fails, wrong_size, sizes);
  end
endmodule
