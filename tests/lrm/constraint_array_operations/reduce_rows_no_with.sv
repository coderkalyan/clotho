// The elements of m are arrays, which have no addition, so the with clause is required.
module t;
  class C;
    rand bit [3:0] m[2][2];
    constraint c { m.sum() == 5; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
