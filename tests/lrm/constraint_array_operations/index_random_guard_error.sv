// A state index outside the array is an error from state alone, which a random guard does not
// discard (Figure 18-3, applied to !b || body by a ruling). The call returns 0 even though b
// can only be 0, and changes nothing (18.6.3).
module t;
  class C;
    rand bit b;
    rand bit [3:0] n;
    bit [3:0] a[2] = '{1, 2};
    int i = 7;
    constraint c { b -> n == a[i]; }
    constraint off { b == 0; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.n = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
