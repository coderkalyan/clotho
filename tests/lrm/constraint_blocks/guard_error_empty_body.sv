// An error in a guard is an error of the constraint also where the guard has an empty body
// (18.5.12).
module t;
  class C;
    rand bit [3:0] x;
    int z;
    constraint c { if (4 / z == 1) { } }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
    c.z = 4;
    $display("%0d", c.randomize());
  end
endmodule
