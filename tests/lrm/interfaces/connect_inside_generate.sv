// 25.3: inside a generate block, a port connects to the interface of that same block.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p);
  logic [7:0] got;
  assign got = p.v + 8'd100;
endmodule

module top;
  for (genvar g = 0; g < 3; g++) begin : lane
    bus i();
    m u(.p(i));
    initial i.v = g + 1;
  end
  initial #1 $display("%0d %0d %0d", lane[0].u.got, lane[1].u.got, lane[2].u.got);
endmodule
