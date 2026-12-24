// 25.5: a modport named in the module header gives the directions as seen from
// inside that module. The connection can name the same modport again.
interface bus;
  logic [7:0] a, b;
  modport initiator (output a, input b);
  modport target (input a, output b);
endinterface

module m (bus.initiator p);
  initial begin
    #1 p.a = 8'h11;
    #1 $display("initiator reads b=%h", p.b);
  end
endmodule

module s (bus.target p);
  initial begin
    #1 p.b = 8'h22;
    #2 $display("target reads a=%h", p.a);
  end
endmodule

module top;
  bus i();
  m u1(.p(i.initiator));
  s u2(.p(i));
endmodule
