// A soft constraint in a disabled block is ignored and overrides nothing (18.5.13.1, 18.9).
module t;
  class C;
    rand bit [3:0] x;
    constraint low { soft x == 1; }
    constraint high { soft x == 2; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.high.constraint_mode(0);
    ret = c.randomize();
    $display("disabled: returned %0d x=%0d", ret, c.x);
    c.high.constraint_mode(1);
    ret = c.randomize();
    $display("enabled: returned %0d x=%0d", ret, c.x);
  end
endmodule
