// 10.6.2: the forced value is the value of the net, so what reads the net follows it.
module top;
  logic a = 1'b0;
  wire w;
  wire y;

  assign w = a;
  assign y = ~w;

  initial begin
    #1 $display("driven: %b", y);
    force w = 1'b1;
    #1 $display("forced: %b", y);
    release w;
    #1 $display("released: %b", y);
  end
endmodule
