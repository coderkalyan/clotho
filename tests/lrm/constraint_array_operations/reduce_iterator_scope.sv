// The scope of the iterator is the with expression, so e is not declared after it.
module t;
  class C;
    rand bit [3:0] a[2];
    constraint c { a.sum(e) with (e) == e; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
