// 25.5.4: port identifiers have their own name space in each modport, so a port
// can have the name of an interface item that it does not refer to.
interface bus;
  logic [7:0] a = 8'h11, b = 8'h22;
  modport swapped (input .a(b), .b(a));
endinterface

module show (bus.swapped p);
  initial #1 $display("a=%h b=%h", p.a, p.b);
endmodule

module top;
  bus i();
  show u(.p(i));
endmodule
