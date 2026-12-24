// Unlike assign, an alias takes no delay.
module top;
  wire a, b;
  alias #1 a = b;
endmodule
