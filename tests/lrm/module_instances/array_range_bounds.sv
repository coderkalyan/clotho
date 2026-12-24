// 28.3.5: a range needs no bound of zero. Equal bounds make an array of one instance.
module top;
  logic [1:0] d = 2'b10;
  logic [5:0] e = 6'b11_10_01;
  show one[7:7](d);
  show three[-1:1](e);
  initial begin
    #1;
    $display("one 7: %b", one[7].d);
    $display("three -1 0 1: %b %b %b", three[-1].d, three[0].d, three[1].d);
  end
endmodule

module show(input logic [1:0] d);
endmodule
