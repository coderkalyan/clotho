// A name in the identifier list that the object does not have is harmless if the block does
// not use it (18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with (x, n) { x == 100; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
