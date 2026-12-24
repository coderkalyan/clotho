// The implicit list of always @* includes one member read through two handles, in
// both instances.
interface bus;
  logic a = 0;
endinterface

module top;
  bus i0();
  bus i1();
  virtual bus w = i0, v = i1;
  logic y;

  always @* y = w.a & v.a;

  initial begin
    #1 i0.a = 1;
    #1 i1.a = 1;
    #1 $display("second handle changed %b", y);
    i0.a = 0;
    #1 $display("first handle changed %b", y);
  end
endmodule
