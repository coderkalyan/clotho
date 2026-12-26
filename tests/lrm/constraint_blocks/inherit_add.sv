// A derived constraint with a new name is added to the inherited ones (18.5.2).
module t;
  class B;
    rand bit [7:0] x;
    constraint low { x < 101; }
  endclass

  class D extends B;
    constraint high { x > 99; }
  endclass

  D d;
  int ret;

  initial begin
    d = new;
    ret = d.randomize();
    $display("returned %0d: %0d", ret, d.x);
  end
endmodule
