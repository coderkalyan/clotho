module top;
  typedef struct {
    logic x;
    logic y;
  } s_t;
  s_t a;
  s_t v;
  initial begin
    force v = a;
  end
endmodule
