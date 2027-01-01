// 23.3.3.2, 25.9: two ref ports connected to one variable are that variable, both of them.
// `split` connects the same variable to its first port and another to its second.
interface bus(ref int p, ref int q);
  int n = 0;
endinterface

module top;
  int x = 1, y = 2;
  bus same(.p(x), .q(x));
  bus split(.p(x), .q(y));
  virtual bus v;

  initial begin
    v = same;
    v.p = 10;
    $display("%0d %0d %0d %0d", v.p, v.q, x, y);
    v.q += 5;
    $display("%0d %0d %0d %0d", v.p, v.q, x, y);
    v = split;
    $display("%0d %0d", v.p, v.q);
    v.q = 20;
    v.p = 30;
    $display("%0d %0d %0d %0d", v.p, v.q, x, y);
    v = same;
    $display("%0d %0d", v.p, v.q);
  end
endmodule
