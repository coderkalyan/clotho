// The members of an inside set can be random variables, which the constraint then restricts too
// (11.4.13, 18.3). The bounds are in inside_random_bounds.
module t;
  class Members;
    rand bit [7:0] x, m[2];
    constraint c { x inside {m}; x == 200; m[0] == 0; }
  endclass

  Members a;
  int ret;

  initial begin
    a = new;
    ret = a.randomize();
    $display("members returned %0d: %0d", ret, a.m[1]);
  end
endmodule
