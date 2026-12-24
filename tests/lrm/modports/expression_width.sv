// 25.5.4: the type of the port is the self-determined type of its expression, so
// an 8-bit sum loses its carry even where the port is used in a wider context.
interface bus;
  logic [7:0] a = 8'hff, b = 8'h01;
  modport mp (input .S(a + b));
endinterface

module show (bus.mp p);
  logic [15:0] wide;
  initial begin
    #1 wide = p.S;
    $display("bits=%0d wide=%h", $bits(p.S), wide);
  end
endmodule

module top;
  bus i();
  show u(.p(i));
endmodule
