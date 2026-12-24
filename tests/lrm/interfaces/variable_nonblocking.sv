// 25.3.2, 10.4.2: a nonblocking assignment through a port updates after all have read.
interface bus(input logic clk);
  int x = 1;
  int y = 2;
endinterface

module x_from_y(bus p);
  always @(posedge p.clk) p.x <= p.y;
endmodule

module y_from_x(bus p);
  always @(posedge p.clk) p.y <= p.x;
endmodule

module reader(bus p);
  int got;
  always @(posedge p.clk) got = p.x;
endmodule

module top;
  logic clk = 0;
  bus i(.clk(clk));
  x_from_y a(.p(i));
  y_from_x b(.p(i));
  reader c(.p(i));
  initial begin
    #5 clk = 1;
    #1 $display("x=%0d y=%0d got=%0d", i.x, i.y, c.got);
  end
endmodule
