// 10.6.2, 23.3.3, 25.9: a force on the net connected to a port overrides what
// is driven through a handle, until it is released.
interface bus(inout wire [3:0] n);
  logic [3:0] d = 'z;
  assign n = d;
endinterface

module top;
  wire [3:0] w;
  bus i(w);
  virtual bus v = i;

  initial begin
    v.d = 4'h2;
    force w = 4'h8;
    v.d = 4'h3;
    #1 $display("%h %h", w, v.n);
    release w;
    #1 $display("%h %h", w, v.n);
  end
endmodule
