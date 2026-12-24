// 25.5.4: a port that is a signed variable is signed.
interface bus;
  logic signed [7:0] s = -8'sd2;
  modport mp (input .V(s));
endinterface

module show (bus.mp p);
  logic [15:0] wide;
  initial begin
    #1 wide = p.V;
    $display("%h", wide);
  end
endmodule

module top;
  bus i();
  show u(.p(i));
endmodule
