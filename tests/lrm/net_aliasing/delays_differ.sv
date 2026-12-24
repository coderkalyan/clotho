// One net has one delay. No delay means zero, which differs from 3.
module top;
  wire #3 a;
  wire b;
  alias a = b;
endmodule
