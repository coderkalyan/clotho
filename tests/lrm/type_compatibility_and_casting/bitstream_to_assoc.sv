// An associative array cannot be the destination of a bit-stream cast.
module top;
  typedef byte aa_t [int];
  aa_t aa;
  int i;
  initial begin
    aa = aa_t'(i);
    $display("done");
  end
endmodule
