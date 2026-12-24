// 25.3.2, 6.5: drivers from several modules on one interface net are resolved.
interface bus;
  wire [3:0] n;
endinterface

module driver(bus p, input logic [3:0] d);
  assign p.n = d;
endmodule

module top;
  logic [3:0] x, y;
  bus i();
  driver a(.p(i), .d(x));
  driver b(.p(i), .d(y));
  initial begin
    x = 4'bzzzz;
    y = 4'bzzzz;
    #1 $display("none %b", i.n);
    x = 4'b1010;
    #1 $display("one %b", i.n);
    y = 4'b1z01;
    #1 $display("both %b", i.n);
    x = 4'bzzzz;
    #1 $display("other %b", i.n);
  end
endmodule
