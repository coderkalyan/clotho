// 23.3.3.5: a single interface is connected to every instance of a module array.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p);
  logic [7:0] got;
  assign got = p.v;
endmodule

module top;
  bus i();
  m u[3](.p(i));
  initial begin
    i.v = 8'd77;
    #1 $display("%0d %0d %0d", u[0].got, u[1].got, u[2].got);
  end
endmodule
