// a[p +: 3] has the elements p to p+2 and a[p -: 3] the elements p-2 to p, in the index numbers
// of the declaration and whatever its direction (7.4.5, 11.5.1). Element i holds 2**i.
module t;
  class C;
    rand int up_plus, up_minus, down_plus, down_minus;
    int up[3:8] = '{8, 16, 32, 64, 128, 256};
    int down[8:3] = '{256, 128, 64, 32, 16, 8};
    int p;
    constraint c {
      up_plus == up[p +: 3].sum();
      up_minus == up[p -: 3].sum();
      down_plus == down[p +: 3].sum();
      down_minus == down[p -: 3].sum();
    }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    ret = c.randomize();
    $display("%0d returned %0d: [3:8] +: %0d -: %0d, [8:3] +: %0d -: %0d", p, ret,
             c.up_plus, c.up_minus, c.down_plus, c.down_minus);
  endtask

  initial begin
    c = new;
    show(5);
    show(6);
  end
endmodule
