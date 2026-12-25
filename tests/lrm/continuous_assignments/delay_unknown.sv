// Ruling on 9.4.1 and 10.3.3: a delay with any x or z bit is zero, in every form of
// continuous assignment, and it is converted before the smallest delay is chosen.
module top;
  parameter logic [3:0] PX = 4'b1x01;
  logic [3:0] dx = 4'b1x01;
  logic a, v;
  wire n1, n3, nz, m;
  assign #PX n1 = a;
  wire #(PX) n2 = a;
  assign #(dx) n3 = a;
  assign #(dx) v = a;
  assign #(4'b0z01) nz = a;
  assign #(9, 4'bxxxx) m = a;
  initial begin
    a = 1'b0;
    #10 a = 1'b1;
    #1;
    $display("11 parameter, assign       %b", n1);
    $display("11 parameter, declaration  %b", n2);
    $display("11 variable, net target    %b", n3);
    $display("11 variable, var target    %b", v);
    $display("11 z bit                   %b", nz);
    #19 a = 1'bx;
    #1 $display("31 smallest of 9 and x     %b", m);
  end
endmodule
