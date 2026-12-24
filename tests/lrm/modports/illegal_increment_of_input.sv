// 25.5, 11.4.2, 23.3.3.2: an increment is an assignment, so an input of the
// modport cannot be incremented.
interface bus;
  logic [7:0] q, v;
  modport mp (output q, input v);
endinterface

module drive (bus.mp p);
  initial begin
    #1 p.q = 8'h05;
    p.q++;
    p.v++; // illegal
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
endmodule
