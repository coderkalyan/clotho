// A state index outside the array is an evaluation error (ruling, 18.5.12), although a read
// there would give 0 elsewhere (7.4.5). The call returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] n;
    bit [3:0] a[2] = '{1, 2};
    int i = 2;
    constraint c { n == a[i]; }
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
