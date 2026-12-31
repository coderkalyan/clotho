// The members of a unique group shall have equivalent types; only one is 2-state (6.22.2).
module t;
  class C;
    rand bit [7:0] a[2];
    rand logic [7:0] b[2];
    constraint u { unique {a, b}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
