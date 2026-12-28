// en -> x > 15 is equivalent to !en || x > 15. With en = 0 that is TRUE || RANDOM,
// which is TRUE, and its negation is FALSE for every x. The size is then not
// constrained, and the queue keeps its two elements.
module top;
  class C;
    bit en;
    rand bit [4:0] x;
    rand bit [7:0] q[$:7];
    constraint c { if (!(en -> x > 15)) q.size() == 4; }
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
