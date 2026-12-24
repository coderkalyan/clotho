// 25.5, 23.3.3.2: a variable listed as input cannot be assigned in the module.
interface bus;
  logic [7:0] q, v;
  modport mp (output q, input v);
endinterface

module drive (bus.mp p);
  initial begin
    #1 p.q = 8'h05;
    p.v = 8'h06; // illegal
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
endmodule
