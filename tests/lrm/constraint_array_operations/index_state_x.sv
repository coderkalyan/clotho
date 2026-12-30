// An x bit in a state index is an evaluation error (18.3), although the element type is 2-state
// and the known bits are 0. The call returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] n;
    bit [3:0] a[2] = '{1, 2};
    logic i = 1'bx;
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
