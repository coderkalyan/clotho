// 7.12.2, 6.19.4: enumerated elements sort by value, not by place in the declaration.
module top;
  typedef enum {C = 9, A = 1, B = 5} letter_t;
  letter_t q[$] = '{B, C, A};
  initial begin
    q.sort();
    foreach (q[i]) $display("%s", q[i].name());
  end
endmodule
