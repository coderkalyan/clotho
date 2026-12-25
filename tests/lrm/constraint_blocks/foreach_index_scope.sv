// The scope of a loop variable is its foreach, where it hides a class property of the same
// name (18.5.7.1).
module t;
  class C;
    rand bit [7:0] i, a[3];
    constraint c {
      foreach (a[i]) a[i] == i;
      i == 200;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: i=%0d a=%0d %0d %0d", ret, c.i, c.a[0], c.a[1], c.a[2]);
  end
endmodule
