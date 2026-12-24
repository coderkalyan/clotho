// 23.11, 23.3.3.4: a bound instance can be connected to an interface port of the target,
// and gets the interface of that target instance.
interface bus #(parameter int ID = 0) ();
  int id = ID;
endinterface

module tgt(bus b);
endmodule

module mon(bus m);
  int seen;
  initial #1 seen = m.id;
endmodule

module top;
  bus #(1) b1();
  bus #(2) b2();
  tgt t1(b1);
  tgt t2(b2);
  bind tgt mon chk(b);
  initial #2 $display("t1: %0d, t2: %0d", t1.chk.seen, t2.chk.seen);
endmodule
