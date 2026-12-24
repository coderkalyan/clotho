// 25.5.4, 11.8.1: a port that is a part-select is unsigned, even when it selects
// all the bits of a signed variable.
interface bus;
  logic signed [7:0] s = -8'sd2;
  modport mp (input .U(s[7:0]));
endinterface

module show (bus.mp p);
  logic [15:0] wide;
  initial begin
    #1 wide = p.U;
    $display("%h", wide);
  end
endmodule

module top;
  bus i();
  show u(.p(i));
endmodule
