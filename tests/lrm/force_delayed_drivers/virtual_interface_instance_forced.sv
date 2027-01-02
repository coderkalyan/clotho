// One of two interface instances is forced by its instance name. A virtual
// interface that refers to each in turn writes the source and reads the target.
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
    vi = i0;
    vi.a = 8'h01;
    vi = i1;
    vi.a = 8'h02;
    #10 force i0.v = 8'hff;
    vi = i0;
    vi.a = 8'h11;
    vi = i1;
    vi.a = 8'h22;
    #10;
    vi = i0;
    $display("forced i0=%h", vi.v);
    vi = i1;
    $display("forced i1=%h", vi.v);
    release i0.v;
    #10;
    vi = i0;
    $display("released i0=%h", vi.v);
    vi = i1;
    $display("released i1=%h", vi.v);
    $finish;
  end
endmodule
