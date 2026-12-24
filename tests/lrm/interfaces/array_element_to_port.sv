// 23.3.3.4, 23.6: in a generate loop, each element of an interface array goes to one port.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p, input logic [7:0] d);
  initial #1 p.v = p.v + d;
endmodule

module top;
  bus arr[4:2]();
  for (genvar g = 2; g <= 4; g++) begin : l
    m u(.p(arr[g]), .d(8'(16 * g)));
  end
  initial begin
    arr[4].v = 8'h04;
    arr[3].v = 8'h03;
    arr[2].v = 8'h02;
    #2 $display("%h %h %h", arr[4].v, arr[3].v, arr[2].v);
  end
endmodule
