// 25.5.4: the type of a port is that of its expression, so a port without an
// expression has no type and cannot be used in the module.
interface bus;
  logic [7:0] v;
  modport mp (output .N(), .P(v));
endinterface

module drive (bus.mp p);
  initial begin
    #1 p.P = 8'h11;
    p.N = 8'h22; // illegal
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
endmodule
