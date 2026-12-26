// A block that replaces an inherited one has the priority of the derived class, not that of the
// block it replaces (18.5.13.1, 18.5.2).
module t;
  class B;
    rand bit [3:0] x;
    constraint first { soft x == 1; }
    constraint second { soft x == 2; }
  endclass

  class D extends B;
    constraint first { soft x == 3; }
  endclass

  D d;
  int ret;

  initial begin
    d = new;
    ret = d.randomize();
    $display("returned %0d x=%0d", ret, d.x);
  end
endmodule
