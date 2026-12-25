// 7.10.1, 7.10.2.4, 7.10.2.5, Table 7-1: in a nonexistent struct element, a member
// with an initial assignment has that value and the others have the value for
// their type, for an index and for a pop of an emptied queue.
module top;
  typedef struct {
    int a = 5;
    integer b;
  } item_t;

  item_t q[$];
  item_t s;

  initial begin
    s.a = 1;
    s.b = 2;
    q.push_back(s);
    s = q[3];
    $display("index %0d %0d", s.a, s.b);
    s = q.pop_front();
    $display("element %0d %0d", s.a, s.b);
    s = q.pop_front();
    $display("pop_front %0d %0d", s.a, s.b);
    s.a = 1;
    s.b = 2;
    s = q.pop_back();
    $display("pop_back %0d %0d", s.a, s.b);
  end
endmodule
