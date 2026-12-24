// 4.9.5, 4.9.6, 28.8: inout ports join nets, so a switch network spans module instances.
module sw (inout wire a, inout wire b, input wire c);
  tranif1 t1 (a, b, c);
endmodule

module top;
  logic ex, ey, c1, c2;
  wire x, m, y;
  bufif1 g1 (x, 1'b1, ex);
  bufif1 g2 (y, 1'b0, ey);
  sw s1 (x, m, c1);
  sw s2 (m, y, c2);
  initial begin
    ex = 1'b1; ey = 1'b0; c1 = 1'b1; c2 = 1'b1;
    #1 $display("x drives, both on:    %v %v %v", x, m, y);
    c2 = 1'b0;
    #1 $display("x drives, second off: %v %v %v", x, m, y);
    ex = 1'b0; ey = 1'b1; c2 = 1'b1;
    #1 $display("y drives, both on:    %v %v %v", x, m, y);
  end
endmodule
