// One 4-state member makes the stream 4-state; only the 2-state parts of the destination lose x and z.
module top;
  typedef struct {bit [3:0] a; logic [3:0] b;} mixed_t;
  typedef logic [7:0] vector_t;
  mixed_t m;
  initial begin
    m.a = 4'b0101;
    m.b = 4'b1x0z;
    $display("from %b", vector_t'(m));
    m = mixed_t'(8'bx1z01x0z);
    $display("to %b %b", m.a, m.b);
  end
endmodule
