// 25.4: an external wire on the inout ports of two interfaces is common to both.
interface link(inout wire [3:0] c);
endinterface

module driver(link p, input logic [3:0] d);
  assign p.c = d;
endmodule

module top;
  wire [3:0] w;
  logic [3:0] x, y;
  link i1(w);
  link i2(w);
  driver a(.p(i1), .d(x));
  driver b(.p(i2), .d(y));
  initial begin
    x = 4'b10zz;
    y = 4'bzz01;
    #1 $display("%b %b %b", w, i1.c, i2.c);
  end
endmodule
