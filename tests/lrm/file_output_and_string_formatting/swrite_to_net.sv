// The output must be a variable, not a net.
module swrite_to_net;
  wire [15:0] w;
  initial $swrite(w, "12");
endmodule
