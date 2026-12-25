module top;
  typedef struct {
    int i;
    real r;
  } mixed_t;
  mixed_t s;
  bit u;
  initial begin
    s.i = 1;
    s.r = 1.0;
    u = $isunknown(s);
    $display("done");
  end
endmodule
