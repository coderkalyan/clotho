// The forward type before :: must turn out to be a class.
module top;
  typedef C; typedef C::T c_t; typedef struct {int T;} C;
  initial $display("done");
endmodule
