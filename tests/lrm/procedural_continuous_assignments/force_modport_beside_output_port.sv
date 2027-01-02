// 6.5, 10.6.2, 23.3.3.2, 25.5: a force through a modport holds the interface's variable and
// not the variable of the output port that drives it, and release gives it that value again.
interface pair_if;
  int v;
  modport user(ref v);
endinterface

module forcer(pair_if.user i);
  initial begin
    #1 force i.v = 9;
    #2 release i.v;
  end
endmodule

module source(output int q);
  initial q = 1;
endmodule

module top;
  pair_if a();
  forcer f(a);
  source s(a.v);
  initial begin
    #2 $display("%0d %0d", a.v, s.q);
    #2 $display("%0d %0d", a.v, s.q);
  end
endmodule
