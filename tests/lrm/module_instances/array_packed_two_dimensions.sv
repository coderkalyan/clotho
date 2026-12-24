// 23.3.3.5: over an array of instances with two dimensions, a vector is split from its
// right end, starting at the right-hand indices and stepping the rightmost one first.
module top;
  logic [23:0] d = 24'h543210;
  show u[1:0][0:2](d);
  initial begin
    #1;
    $display("0,2: %h", u[0][2].d);
    $display("0,1: %h", u[0][1].d);
    $display("0,0: %h", u[0][0].d);
    $display("1,2: %h", u[1][2].d);
    $display("1,1: %h", u[1][1].d);
    $display("1,0: %h", u[1][0].d);
  end
endmodule

module show(input logic [3:0] d);
endmodule
