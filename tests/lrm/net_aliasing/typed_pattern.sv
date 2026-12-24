// A net_lvalue may be an assignment pattern with a type. hi is the leftmost
// element of pair_t.
module top;
  typedef logic [1:0][3:0] pair_t;
  wire [7:0] w;
  wire [3:0] hi, lo;
  assign w = 8'ha5;
  alias pair_t'{hi, lo} = w;

  initial begin
    #1 $display("hi=%h lo=%h", hi, lo);
    $finish;
  end
endmodule
