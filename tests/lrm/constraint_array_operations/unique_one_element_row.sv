// A row of one element that an index does not select is the only member of its unique group,
// and a group of fewer than two members has no effect (18.5.4, docs/lrm/991.md).
module t;
  class C;
    rand bit [3:0] n[2][1];
    int i = 7;
    constraint c { unique { n[i] }; }
  endclass

  C c = new;
  int ret;

  initial begin
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
