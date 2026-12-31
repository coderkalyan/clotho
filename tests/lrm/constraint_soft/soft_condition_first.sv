// A soft constraint under a condition has the priority of its place in the block: the unconditional
// one after it prevails (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x;
    bit m;
    constraint c { if (m) soft x == 2; soft x == 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.m = 1;
    ret = c.randomize();
    $display("returned %0d x=%0d", ret, c.x);
  end
endmodule
