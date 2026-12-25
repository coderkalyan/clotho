// When randomize() fails, all random variables keep their values, also those that the
// contradiction does not involve (18.6.3).
module t;
  class C;
    rand bit [7:0] free, a, arr[2];
    constraint c { a > 5; a < 3; arr[0] == 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.free = 11;
    c.a = 22;
    c.arr[0] = 33;
    c.arr[1] = 44;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d %0d", ret, c.free, c.a, c.arr[0], c.arr[1]);
  end
endmodule
