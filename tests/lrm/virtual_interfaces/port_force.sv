// 10.6.2, 23.3.3, 25.9: a force on the variable or net connected to a port overrides what
// is written or driven through a handle, until it is released.
interface bus(ref int p, inout wire [3:0] n);
  logic [3:0] d = 'z;
  assign n = d;
endinterface

module top;
  int x = 1;
  wire [3:0] w;
  bus i(x, w);
  virtual bus v = i;

  initial begin
    v.d = 4'h2;
    force x = 5;
    force w = 4'h8;
    v.p = 7;
    v.p <= 9;
    v.d = 4'h3;
    #1 $display("%0d %0d %h %h", x, v.p, w, v.n);
    v.p += 100;
    $display("%0d %0d", x, v.p);
    release x;
    release w;
    #1 $display("%0d %0d %h %h", x, v.p, w, v.n);
    v.p = 11;
    $display("%0d %0d", x, v.p);
  end
endmodule
