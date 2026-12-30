// An iterator argument without a with clause is illegal.
module t;
  class C;
    rand bit [3:0] a[2];
    constraint c { a.sum(e) == 5; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
