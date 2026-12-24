// Table 19-1: each instance without a name gets a unique one, also when covergroups in
// different scopes are called the same.
module sub;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg p, q;
  initial begin
    p = new;
    q = new;
  end
endmodule

module t;
  sub s1();
  sub s2();
  initial begin
    #1;
    $display("same covergroup: %0d", s1.p.option.name != s1.q.option.name);
    $display("same variable, other scope: %0d", s1.p.option.name != s2.p.option.name);
    $display("other variable, other scope: %0d", s1.p.option.name != s2.q.option.name);
  end
endmodule
