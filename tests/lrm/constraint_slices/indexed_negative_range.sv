// The base of an indexed slice is an index of the declared range (7.4.5), which can be negative.
// It is valid here although it is below 0.
module t;
  class C;
    rand int plus, minus;
    int a[-2:2] = '{1, 2, 4, 8, 16};
    int first, last;
    constraint c {
      plus == a[first +: 3].sum();
      minus == a[last -: 2].sum();
    }
  endclass

  C c;

  task automatic show(int first, int last);
    int ret;
    c.first = first;
    c.last = last;
    ret = c.randomize();
    $display("returned %0d: a[%0d +: 3] %0d, a[%0d -: 2] %0d",
             ret, first, c.plus, last, c.minus);
  endtask

  initial begin
    c = new;
    show(-1, -1);
    show(0, 1);
  end
endmodule
