// 23.4, 25.3: a nested interface sees the names of the instance that encloses it.
interface outer;
  int x;
  interface inner;
    int seen;
    assign seen = x + 1;
  endinterface
  inner n();
endinterface

module holder;
  int x = 30;
  interface inner;
    int seen;
    assign seen = x + 1;
  endinterface
  inner n();
endmodule

module top;
  outer a();
  outer b();
  holder h();
  initial begin
    a.x = 7;
    b.x = 20;
    #1 $display("in interface: %0d %0d", a.n.seen, b.n.seen);
    $display("in module: %0d", h.n.seen);
  end
endmodule
