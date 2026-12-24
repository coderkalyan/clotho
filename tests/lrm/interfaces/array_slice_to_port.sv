// 7.4.5, 23.3.3.5: a constant slice of an interface array connects to a port array of its size.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p[0:1]);
  logic [7:0] p0, p1;
  assign p0 = p[0].v;
  assign p1 = p[1].v;
endmodule

module top;
  bus arr[3:0]();
  m a(.p(arr[3:2]));
  m b(.p(arr[1 +: 2]));
  for (genvar g = 0; g < 4; g++) begin : l
    initial arr[g].v = g;
  end
  initial begin
    #1 $display("arr[3:2]: %0d %0d", a.p0, a.p1);
    $display("arr[1 +: 2]: %0d %0d", b.p0, b.p1);
  end
endmodule
