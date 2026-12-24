// 10.4.2: a member of an automatic structure is part of an automatic variable.
module top;
  typedef struct {
    int x;
    int y;
  } pair_t;

  initial begin
    automatic pair_t s;
    s.x <= 1;
  end
endmodule
