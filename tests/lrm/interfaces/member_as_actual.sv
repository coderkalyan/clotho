// 25.2, 23.3.3.2: interface members are actuals for ordinary input and output ports.
interface bus;
  logic [3:0] a;
  logic [3:0] y;
endinterface

module inv(input logic [3:0] a, output logic [3:0] y);
  assign y = ~a;
endmodule

module m(bus p);
  inv g(.a(p.a), .y(p.y));
endmodule

module top;
  bus i();
  m u(.p(i));
  initial begin
    i.a = 4'b0011;
    #1 $display("%b", i.y);
    i.a = 4'b0100;
    #1 $display("%b", i.y);
  end
endmodule
