// 4.9.1, 9.2.2.2.1: a cast of a struct reads all of it, so a change deep inside it re-evaluates the cast.
module top;
  typedef struct {
    logic [7:0] a;
    logic [7:0] b [2];
  } rec_t;
  typedef logic [23:0] vector_t;
  rec_t s;
  logic [23:0] by_assign, by_comb;
  assign by_assign = vector_t'(s);
  always_comb by_comb = vector_t'(s);
  initial begin
    s.a = 8'h11;
    s.b[0] = 8'h22;
    s.b[1] = 8'h33;
    #1 $display("assign %h always_comb %h", by_assign, by_comb);
    s.b[1] = 8'h44;
    #1 $display("assign %h always_comb %h", by_assign, by_comb);
  end
endmodule
