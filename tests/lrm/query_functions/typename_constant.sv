// 20.6.1: $typename is an elaboration-time constant, also when the operand is a
// variable.
module top;
  int  v;
  real r;
  localparam string N = $typename(v);
  string branch;
  if ($typename(r) == "real") begin : g
    initial branch = "real";
  end
  else begin : g
    initial branch = "other";
  end
  initial begin
    #1;
    $display("localparam %s", N);
    $display("generate %s", branch);
  end
endmodule
