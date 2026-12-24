// 25.5.2, 23.3.3.2: when only the connection names the modport, each instance of
// a module has the directions of its own connection. The access and the
// connections share a line, because the LRM does not say which is reported.
interface bus;
  logic [7:0] v;
  modport wr (output v);
  modport rd (input v);
endinterface

module drive (bus p); initial #1 p.v = 8'h06; endmodule  module top; bus b(); drive u1(.p(b.wr)); drive u2(.p(b.rd)); endmodule // illegal
