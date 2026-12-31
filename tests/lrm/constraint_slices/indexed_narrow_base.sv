// The width of the base's type does not limit the elements of an indexed slice (7.4.5, 11.5.1):
// with a 2-bit base of 3, d[base +: 2] has the elements 3 and 4, and 3 + 1 does not wrap to 0.
module t;
  class C;
    rand int plus, minus;
    int d[] = '{1, 2, 4, 8, 16, 32};
    bit [1:0] base;
    constraint c {
      plus == d[base +: 2].sum();
      minus == d[base -: 2].sum();
    }
  endclass

  C c;

  task automatic show(bit [1:0] base);
    int ret;
    c.base = base;
    ret = c.randomize();
    $display("%0d returned %0d: +: %0d -: %0d", base, ret, c.plus, c.minus);
  endtask

  initial begin
    c = new;
    show(3);
    show(2);
  end
endmodule
