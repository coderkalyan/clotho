// 20.10.1, A.1.6: an elaboration severity task in an interface executes.
interface bus #(parameter int W = 4) ();
  if (W > 4) $error("W is %0d", W);
  logic [W-1:0] d;
endinterface
module top;
  bus #(.W(5)) b ();
  initial $display("simulated");
endmodule
