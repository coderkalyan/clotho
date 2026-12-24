// 20.10.1, A.1.6: an interface may hold an elaboration severity task; this one is not selected.
interface bus #(parameter int W = 8) ();
  if (W > 4) $error("W is %0d", W);
  logic [W-1:0] d;
endinterface
module top;
  bus #(.W(4)) b ();
  initial $display("%0d bits", $bits(b.d));
endmodule
