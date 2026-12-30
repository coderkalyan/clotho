// A state value of the caller's that has an x or z bit makes the constraint that reads it an
// error: the call returns 0 and stores nothing (18.3, 18.5.12, 18.6.3).
module t;
  class C;
    rand bit [3:0] x;
  endclass
  C c;
  logic [3:0] n = 4'bx00x;
  int ret;
  initial begin
    c = new;
    c.x = 5;
    ret = c.randomize() with { x == n; };
    $display("%0d %0d", ret, c.x);
  end
endmodule
