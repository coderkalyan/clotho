// An inline block outside the class cannot use a local member of the object. The caller has
// no variable of that name either.
module t;
  class C;
    rand bit [15:0] x;
    local int n = 1;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { x == n; });
  end
endmodule
