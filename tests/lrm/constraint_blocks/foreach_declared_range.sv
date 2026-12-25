// foreach iterates over the declared index range, here 5 down to 2 (18.5.7.1).
module t;
  class C;
    rand bit [7:0] a[5:2];
    constraint c { foreach (a[i]) a[i] == i; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: a[5]=%0d a[4]=%0d a[3]=%0d a[2]=%0d",
             ret, c.a[5], c.a[4], c.a[3], c.a[2]);
  end
endmodule
