// Priority decides, not the number of soft constraints that can be kept: the last one contradicts
// each of the two before it and prevails (18.5.13.1).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { soft x < 3; soft x inside {[1:4]}; soft x == 6; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d", ret, c.x);
  end
endmodule
