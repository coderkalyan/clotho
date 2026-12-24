// 25.7.3, 23.3.3.4: a function is exported and imported through a port that is
// passed down, and a call reaches the exporter of the same interface instance.
interface bus;
  modport server (export function int scale(int x));
  modport client (import function int scale(int x));
endinterface

module provider (bus.server p);
  int factor;
  function int p.scale(int x);
    return x * factor;
  endfunction
endmodule

module user (bus.client p);
  int got;
  initial #1 got = p.scale(7);
endmodule

module pair (bus p);
  provider s(.p(p.server));
  user c(.p(p.client));
endmodule

module top;
  bus b1();
  bus b2();
  pair p1(.p(b1));
  pair p2(.p(b2));
  initial begin
    p1.s.factor = 10;
    p2.s.factor = 100;
    #2 $display("first bus: %0d", p1.c.got);
    $display("second bus: %0d", p2.c.got);
  end
endmodule
