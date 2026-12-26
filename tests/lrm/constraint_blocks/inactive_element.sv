// A single array element can be inactive. It keeps its value, and the constraints on the
// other elements use it (18.8).
module t;
  class C;
    rand bit [7:0] a[3];
    constraint c { foreach (a[i]) if (i > 0) a[i] == a[i - 1] + 10; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.a[1].rand_mode(0);
    c.a[1] = 100;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d", ret, c.a[0], c.a[1], c.a[2]);
  end
endmodule
