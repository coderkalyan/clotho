// 25.5.4, 23.3.3.2: a variable listed as input is a variable port, so it cannot
// be the target of a continuous assignment either.
interface bus;
  logic [7:0] q, v;
  modport mp (output q, input v);
endinterface

module drive (bus.mp p);
  assign p.q = 8'h05;
  assign p.v = 8'h06; // illegal
endmodule

module top;
  bus b();
  drive u(.p(b));
endmodule
