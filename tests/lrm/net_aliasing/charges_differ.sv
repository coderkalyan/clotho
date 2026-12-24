// One net has one charge strength. None given means medium, not small.
module top;
  trireg (small) a;
  trireg b;
  alias a = b;
endmodule
