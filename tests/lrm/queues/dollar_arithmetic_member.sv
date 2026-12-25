// 6.20.7, 7.10: $ with an operator in the select of a queue in a struct, and of a
// queue whose element is indexed further.
module top;
  typedef struct {
    int n;
    int q[$];
  } holder_t;

  holder_t s;
  int nq[$][$] = '{ '{1, 2, 3}, '{4}, '{5, 6} };

  initial begin
    s.q = {1, 2, 3, 4};
    $display("struct %0d", s.q[$-1]);
    $display("outer %0d", nq[$-1][$]);
  end
endmodule
