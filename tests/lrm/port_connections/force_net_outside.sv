// 10.6.2: a force on a net overrides the module output that drives it and
// reaches the input it feeds. Released, the net takes the output's present value.
module source(input [1:0] i, output wire [1:0] o);
  assign o = i;
endmodule

module sink(input wire [1:0] p);
endmodule

module top;
  logic [1:0] i = 2'd1;
  wire [1:0] w;
  source s(i, w);
  sink k(w);

  initial begin
    #1 $display("before %0d %0d", w, k.p);
    force w = 2'd2;
    #1 $display("forced %0d %0d", w, k.p);
    i = 2'd3;
    #1 $display("source changed %0d %0d", w, k.p);
    release w;
    #1 $display("released %0d %0d", w, k.p);
  end
endmodule
