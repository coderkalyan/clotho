// A bound of a queue slice can be any integral expression (7.10.1), so one that does not fit in
// an int is above the queue. Its lower 32 bits do not select an element.
module t;
  class C;
    rand int wide_high, wide_both, unsigned_high;
    int q[$] = {1, 2, 4, 8};
    longint low = 64'h1_0000_0000;
    longint high = 64'h1_0000_0001;
    int unsigned top = 32'hFFFF_FFFF;
    constraint c {
      wide_high == q[0:high].sum();
      wide_both == q[low:high].sum();
      unsigned_high == q[2:top].sum();
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("0 to 2**32+1: %0d", c.wide_high);
    $display("2**32 to 2**32+1: %0d", c.wide_both);
    $display("2 to 2**32-1: %0d", c.unsigned_high);
  end
endmodule
