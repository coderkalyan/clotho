// 23.2.2.2, 23.3.3.5, 23.6: a generic port may be an array, selected by a genvar.
interface bus;
  logic [3:0] v;
endinterface

module m(interface p[3], output logic [11:0] all);
  for (genvar g = 0; g < 3; g++) begin : pack
    assign all[4*g +: 4] = p[g].v;
  end
endmodule

module top;
  logic [11:0] all;
  bus arr[3]();
  m u(.p(arr), .all(all));
  initial begin
    arr[0].v = 4'ha;
    arr[1].v = 4'hb;
    arr[2].v = 4'hc;
    #1 $display("%h", all);
  end
endmodule
