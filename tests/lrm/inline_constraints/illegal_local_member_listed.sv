// A listed name refers to the object, also if it is a local member that cannot be used here.
// The caller's variable is not used instead.
module t;
  class C;
    rand bit [15:0] x;
    local int n = 1;
  endclass

  C c;
  int n = 2;
  initial begin
    c = new;
    $display("%0d", c.randomize() with (x, n) { x == n; });
  end
endmodule
