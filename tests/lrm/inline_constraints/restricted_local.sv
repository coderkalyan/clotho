// local:: refers to the caller also for a name in the identifier list (18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c;
  int x = 100;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with (x) { x == local::x + 1; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
