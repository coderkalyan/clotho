// Each bound of a queue slice keeps its own sign and width (7.10.1, 11.8.1): a byte -1 is below
// the queue, a 3-bit unsigned 7 is above it, and an unsigned upper bound does not make a
// negative lower bound unsigned.
module t;
  class C;
    rand int negative, unsigned_top, mixed;
    int q[$] = {1, 2, 4, 8};
    byte low = -1;
    bit [2:0] high = 1;
    bit [2:0] top = 7;
    constraint c {
      negative == q[low:1].sum();
      unsigned_top == q[1:top].sum();
      mixed == q[low:high].sum();
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("byte -1 to 1: %0d", c.negative);
    $display("1 to unsigned 7: %0d", c.unsigned_top);
    $display("byte -1 to unsigned 1: %0d", c.mixed);
  end
endmodule
