// 6.5: two modules may each continuously assign a different bit of an interface variable.
interface bus;
  logic [1:0] v;
endinterface

module driver #(parameter int B = 0)(bus p, input logic d);
  assign p.v[B] = d;
endmodule

module top;
  logic x, y;
  bus i();
  driver #(0) a(.p(i), .d(x));
  driver #(1) b(.p(i), .d(y));
  initial begin
    x = 1;
    y = 0;
    #1 $display("%b", i.v);
    x = 0;
    y = 1;
    #1 $display("%b", i.v);
  end
endmodule
