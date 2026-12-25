// 20.5: a real passed through a vector port with $realtobits and $bitstoreal;
// both conversions follow later changes of their argument.
module driver (output wire [64:1] net_r);
  real r;
  assign net_r = $realtobits(r);
  initial begin
    r = 1.5;
    #2 r = -0.25;
  end
endmodule

module receiver (input wire [64:1] net_r);
  real r;
  assign r = $bitstoreal(net_r);
  initial begin
    #1 $display("first %h %0.3f", net_r, r);
    #2 $display("second %h %0.3f", net_r, r);
  end
endmodule

module top;
  wire [64:1] w;
  driver d (.net_r(w));
  receiver c (.net_r(w));
endmodule
