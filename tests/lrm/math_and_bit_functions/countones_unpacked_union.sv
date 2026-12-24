module top;
  typedef union {
    int i;
    int unsigned u;
  } either_t;
  either_t e;
  int n;
  initial begin
    e.i = 7;
    n = $countones(e);
    $display("done");
  end
endmodule
