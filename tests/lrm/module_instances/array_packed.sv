// 23.3.3.5, 28.3.6: a vector is split over an array of instances with the LSB at the
// right-hand index of the range, whichever way the range runs. [4] is [0:3] (7.4.2).
module top;
  logic [7:0] d = 8'b11_10_01_00;
  show down[3:0](d);
  show up[0:3](d);
  show size[4](d);
  initial begin
    #1;
    $display("down 3 2 1 0: %b %b %b %b", down[3].d, down[2].d, down[1].d, down[0].d);
    $display("up 0 1 2 3: %b %b %b %b", up[0].d, up[1].d, up[2].d, up[3].d);
    $display("size 0 1 2 3: %b %b %b %b", size[0].d, size[1].d, size[2].d, size[3].d);
  end
endmodule

module show(input logic [1:0] d);
endmodule
