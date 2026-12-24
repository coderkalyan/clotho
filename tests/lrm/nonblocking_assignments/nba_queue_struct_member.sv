// 10.4.2, 6.21: a member of a structure held in a queue is part of the element.
module top;
  typedef struct {
    int x;
    int y;
  } pair_t;

  pair_t q [$];

  initial begin
    q.push_back('{1, 2});
    q[0].x <= 5;
  end
endmodule
