// A local property can be an argument of randomize() only within its class.
module t;
  class C;
    rand bit [15:0] x;
    local rand bit [15:0] hidden;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize(hidden) with { x == 0; });
  end
endmodule
