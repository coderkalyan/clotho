// 4-state operators are illegal in a constraint, and so in a with expression in it.
module t;
  class C;
    rand bit [3:0] a[2];
    constraint c { a.sum() with (int'(item === 4'd1)) == 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
