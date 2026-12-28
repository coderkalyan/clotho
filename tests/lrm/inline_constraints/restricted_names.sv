// With an identifier list, only the listed names refer to the object. Any other name refers
// to the caller, also if the object has a member of that name (18.7).
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  C c;
  int x = 5;
  int lim = 200;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with (x) { x == lim; };
    $display("(x): %0d, %0d", ret, c.x);
    ret = c.randomize() with (x, lim) { x == lim; };
    $display("(x, lim): %0d, %0d", ret, c.x);
  end
endmodule
