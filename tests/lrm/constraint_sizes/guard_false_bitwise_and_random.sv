// 0 & r is 0 for every r, so with en = 0 the guard is false whatever x is. The
// constraint is eliminated, the size is not constrained, and the queue keeps its
// two elements. x takes values on both sides of the limit.
module top;
  class C;
    bit en;
    rand bit [4:0] x;
    rand bit [7:0] q[$:7];
    constraint c { if (en & (x < 16)) q.size() == 4; }
  endclass

  C c;
  bit low, high;
  int fails, resized;

  initial begin
    c = new;
    c.q = {1, 2};
    repeat (100) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() != 2) resized++;
      if (c.x < 16) low = 1;
      else high = 1;
    end
    $display("fails=%0d resized=%0d low=%0d high=%0d", fails, resized, low, high);
  end
endmodule
