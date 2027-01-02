// Force and release through a virtual interface act on the instance it refers
// to when the statement executes. The other instance is still driven.
interface bus;
  logic [7:0] a;
  logic [7:0] v;
  assign #5 v = a;
endinterface

module top;
  bus i0();
  bus i1();
  virtual bus vi;
  initial begin
    i0.a = 8'h01;
    i1.a = 8'h02;
    vi = i0;
    #10 force vi.v = 8'hff;
    #1  vi = i1;
    i0.a = 8'h11;
    i1.a = 8'h22;
    #9  $display("forced i0=%h i1=%h", i0.v, i1.v);
    vi = i0;
    release vi.v;
    #1  $display("released i0=%h i1=%h", i0.v, i1.v);
    $finish;
  end
endmodule
