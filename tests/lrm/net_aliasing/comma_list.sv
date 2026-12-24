// Unlike assign, one alias statement does not take a list with commas.
module top;
  wire a, b, c, d;
  alias a = b, c = d;
endmodule
