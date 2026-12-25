// 25.5, 25.5.2: the modport can be named in the port connection instead, while
// the module header names only the interface.
interface bus;
  logic [7:0] a, b;
  modport initiator (output a, input b);
  modport target (input a, output b);
endinterface

module m (bus p);
  initial begin
    #1 p.a = 8'h11;
    #1 $display("initiator reads b=%h", p.b);
  end
endmodule

module s (bus p);
  initial begin
    #1 p.b = 8'h22;
    #2 $display("target reads a=%h", p.a);
  end
endmodule

module top;
  bus i();
  m u1(.p(i.initiator));
  s u2(.p(i.target));
endmodule
