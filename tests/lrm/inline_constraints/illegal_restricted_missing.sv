// A listed name refers to the object. If the object does not have it, the caller's variable
// is not used instead.
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c;
  int n = 3;
  initial begin
    c = new;
    $display("%0d", c.randomize() with (x, n) { x == n; });
  end
endmodule
