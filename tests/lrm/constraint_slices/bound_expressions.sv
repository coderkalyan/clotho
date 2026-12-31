// The bounds of a queue slice can be arbitrary integral expressions (7.10.1), here with an
// element of a state array, arithmetic and a conditional operator.
module t;
  class C;
    rand int n;
    int q[$] = {1, 2, 4, 8, 16};
    int ends[2] = '{2, 4};
    int k;
    bit wide;
    constraint c { n == q[ends[k] - 1 : (wide ? ends[1] : 2)].sum(); }
  endclass

  C c;

  task automatic show(int k, bit wide);
    int ret;
    c.k = k;
    c.wide = wide;
    ret = c.randomize();
    $display("k %0d, wide %0d returned %0d: %0d", k, wide, ret, c.n);
  endtask

  initial begin
    c = new;
    show(0, 0);
    show(0, 1);
    show(1, 1);
    show(1, 0);
  end
endmodule
