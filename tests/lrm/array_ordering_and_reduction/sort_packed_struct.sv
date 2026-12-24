// 7.12.2, 7.2.1: a packed structure is a single vector, so it sorts without a with clause.
module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } pair_t;
  pair_t q[$] = '{8'h19, 8'h20, 8'h13};
  initial begin
    q.sort();
    foreach (q[i]) $display("%h %h", q[i].hi, q[i].lo);
  end
endmodule
