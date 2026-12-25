// An unpacked union is not a bit-stream type, nor is a struct that contains one.
module top;
  typedef struct {union {int i; bit [31:0] b;} u;} s_t;
  s_t s;
  int y;
  initial begin
    y = int'(s);
    $display("done");
  end
endmodule
