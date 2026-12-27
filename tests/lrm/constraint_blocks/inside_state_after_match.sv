// An x bit in a member of an inside set is an evaluation error of the set, even when an earlier member
// matches, and the set holds no x (LRM 11.3.5, 11.4.13, 18.3, 18.5.12). So `1 inside {1, s}` with an x in
// s fails the call from state alone: the call returns 0 and changes nothing.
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
