// 7.2.1, 6.11.1: an enumeration can be a member of a packed structure.
module t;
  typedef enum logic [1:0] {IDLE = 2'd0, RUN = 2'd2} state_t;
  struct packed {
    logic       v;
    state_t     st;
    logic [1:0] n;
  } s;

  initial begin
    s = 5'b1_10_01;
    $display("%b", s.st == RUN);
    s.st = IDLE;
    $display("%b", s);
  end
endmodule
