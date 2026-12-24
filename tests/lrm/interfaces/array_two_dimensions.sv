// 23.3.3.5: the slowest varying dimension goes to the module array, the rest to each port.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p[3]);
  logic [23:0] got;
  assign got = {p[0].v, p[1].v, p[2].v};
endmodule

module top;
  bus arr[2][3]();
  m u[2](.p(arr));
  for (genvar r = 0; r < 2; r++) begin : row
    for (genvar c = 0; c < 3; c++) begin : col
      initial arr[r][c].v = 16 * r + c;
    end
  end
  initial #1 $display("%h %h", u[0].got, u[1].got);
endmodule
