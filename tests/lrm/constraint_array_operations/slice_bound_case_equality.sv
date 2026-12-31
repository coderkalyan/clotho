// 4-state operators are illegal in a constraint (18.3), also in the bound of a slice that a
// reduction reads.
module t;
  class C;
    rand int x;
    int s[4] = '{1, 2, 3, 4};
    constraint c { x == s[(1 === 1) : 2].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
