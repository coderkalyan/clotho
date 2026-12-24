// A pattern without a type needs an assignment-like context; an alias is none.
module top;
  wire [7:0] w;
  wire [3:0] hi, lo;
  alias '{hi, lo} = w;
endmodule
