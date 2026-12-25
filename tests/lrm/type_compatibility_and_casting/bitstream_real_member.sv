// A struct with a real member is not a bit-stream type, even when the sizes agree.
module top;
  typedef struct {real r;} s_t;
  s_t s;
  longint i;
  initial begin
    i = longint'(s);
    $display("done");
  end
endmodule
