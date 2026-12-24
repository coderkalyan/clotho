// 10.6.2, 23.3.3: a force on an output net inside a module is what the port
// passes on, until it is released.
module source(input [1:0] i, output wire [1:0] o);
  assign o = i;
endmodule

module top;
  logic [1:0] i = 2'd1;
  wire [1:0] w;
  source s(i, w);

  initial begin
    #1 $display("before %0d", w);
    force s.o = 2'd2;
    #1 $display("forced %0d", w);
    i = 2'd3;
    #1 $display("source changed %0d", w);
    release s.o;
    #1 $display("released %0d", w);
  end
endmodule
