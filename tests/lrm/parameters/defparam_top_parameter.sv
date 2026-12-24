// 23.10.1, 23.10.4.1: a defparam may set a parameter of a top-level module, from outside or inside it.
module top;
  parameter int P = 1;
  localparam int D = P * 2;
  parameter int Q = 1;
  defparam Q = 6;
  initial begin
    $display("from another top %0d %0d", P, D);
    $display("from itself %0d", Q);
  end
endmodule
module annotate;
  defparam top.P = 4;
endmodule
