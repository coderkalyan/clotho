// 7.8.6, Table 7-1, 11.2.2: a nonexistent struct entry used as an operand of == has the
// value of the table, and is not allocated.
module top;
  typedef struct {
    int a;
    byte b;
  } pair_t;
  pair_t t[int];
  pair_t zero, other;
  initial begin
    t[1] = '{5, 8'd6};
    zero = '{0, 8'd0};
    other = '{0, 8'd1};
    $display("zero %0d", t[9] == zero);
    $display("other %0d", t[9] == other);
    $display("num %0d", t.num());
  end
endmodule
