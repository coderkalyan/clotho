// 20.5: $bitstoreal reinterprets a double pattern; every pattern that is not
// a NaN comes back unchanged.
module top;
  logic [63:0] v;
  real r;
  initial begin
    v = 64'h400921fb54442d18;
    r = $bitstoreal(v);
    $display("pi %0.6f", r);
    v = 64'h8000000000000000;
    r = $bitstoreal(v);
    $display("negative zero %h", $realtobits(r));
    v = 64'h7ff0000000000000;
    r = $bitstoreal(v);
    $display("infinity %h", $realtobits(r));
    v = 64'h0000000000000001;
    r = $bitstoreal(v);
    $display("subnormal %h", $realtobits(r));
  end
endmodule
