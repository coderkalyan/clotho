// A net with one strength level prints the mnemonic of the level and the
// value. The level is the one declared for the value that is driven.
module top;
  wire (supply0, supply1) su1 = 1'b1;
  wire (supply0, supply1) su0 = 1'b0;
  wire (pull0, pull1)     pu1 = 1'b1;
  wire (weak0, weak1)     we0 = 1'b0;
  wire (pull0, strong1)   pu0 = 1'b0;
  wire                    st1 = 1'b1;
  wire                    hiz = 1'bz;
  wire                    stx = 1'bx;
  initial begin
    #1;
    $display("%v %v %v %v", su1, su0, pu1, we0);
    $display("%v %V", pu0, st1);
    $display("%v %v", hiz, stx);
  end
endmodule
