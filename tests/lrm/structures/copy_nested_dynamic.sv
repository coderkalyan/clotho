// 7.2.2, 7.6: copying a structure copies the strings and queues of a structure inside it,
// a queue of strings included.
module t;
  typedef struct {
    int    q[$];
    string s;
    string names[$];
  } inner_t;
  typedef struct {
    inner_t inner;
    int     y;
  } outer_t;
  outer_t a, b;

  initial begin
    a.y = 9;
    a.inner.s = "hi";
    a.inner.q.push_back(5);
    a.inner.names.push_back("aa");
    a.inner.names.push_back("bb");
    b = a;
    a.inner.q.push_back(6);
    a.inner.s = "bye";
    a.inner.names[0] = "mut";
    $display("a %0d %s %0d %s", a.y, a.inner.s, a.inner.q.size(), a.inner.names[0]);
    $display("b %0d %s", b.y, b.inner.s);
    $display("b %0d: %0d", b.inner.q.size(), b.inner.q[0]);
    $display("b %0d: %s %s", b.inner.names.size(), b.inner.names[0], b.inner.names[1]);
  end
endmodule
