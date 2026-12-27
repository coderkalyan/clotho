// slang's constant folding of inside stops at the first member that matches, so `1 inside {1, s}`
// is not a constant to it. The x bit of s is still read by the set, and fails the call from state
// alone (LRM 11.4.13, 18.5.12): the call returns 0 and changes nothing.
module t;
  class C;
    rand bit [3:0] x;
    logic [3:0] s = 4'bx;
    constraint c { (4'd1 inside {4'd1, s}) == 1; x == 3; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
