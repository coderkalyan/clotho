// 23.11: an interface can be the target of a bind. The instance goes into every instance
// of the interface.
interface bus #(parameter int ID = 0) ();
  int id = ID;
endinterface

interface probe(input integer d);
endinterface

module top;
  bus #(1) b1();
  bus #(2) b2();
  bind bus probe p(id);
  initial #1 $display("b1: %0d, b2: %0d", b1.p.d, b2.p.d);
endmodule
