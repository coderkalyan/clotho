// 23.3.3.5: a packed vector is split over the ports of an interface array.
interface lane(input logic en, input logic d);
endinterface

module top;
  logic en = 1;
  logic [2:0] vec = 3'b011;
  lane l[2:0](.en(en), .d(vec));
  initial #1 $display("%b%b %b%b %b%b", l[2].en, l[2].d, l[1].en, l[1].d, l[0].en, l[0].d);
endmodule
