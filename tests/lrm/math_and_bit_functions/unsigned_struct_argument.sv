module top;
  typedef struct {
    byte a;
    byte b;
  } pair_t;
  pair_t s;
  logic [15:0] v;
  initial begin
    s.a = 1;
    s.b = 2;
    v = $unsigned(s);
    $display("done");
  end
endmodule
