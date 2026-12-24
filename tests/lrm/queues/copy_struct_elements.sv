// 7.10.1, 7.6: a struct element is copied with its array and queue members by a push,
// a copy of the queue, and a read or write of the whole element.
module top;
  typedef struct {
    string names[2];
    int list[$];
  } rec_t;

  rec_t q[$], p[$];
  rec_t r, s;

  function automatic void show(string tag, rec_t v);
    $write("%s: %s %s,", tag, v.names[0], v.names[1]);
    for (int i = 0; i < v.list.size(); i++) $write(" %0d", v.list[i]);
    $write("\n");
  endfunction

  initial begin
    r.names = '{"a", "b"};
    r.list = {1, 2};
    q.push_back(r);
    q.push_back(r);
    r.names[0] = "r";
    r.list[0] = 10;
    p = q;
    p[0].names[1] = "p";
    p[0].list.push_back(20);
    s = q[0];
    s.names[0] = "s";
    s.list[1] = 30;
    q[1] = s;
    s.names[1] = "t";
    s.list[0] = 40;
    show("pushed and read", q[0]);
    show("written", q[1]);
    show("copied", p[0]);
    show("read", s);
    q.delete();
    show("copied, source deleted", p[0]);
    show("read, source deleted", s);
  end
endmodule
