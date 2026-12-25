// 7.10, 7.10.2: struct elements are values. A push copies the struct, the item can be
// an assignment pattern, a member or a whole element can be written in place, and
// insert and delete move elements whole.
module top;
  typedef struct {
    int n;
    string name;
  } item_t;

  item_t q[$];
  item_t s;

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" (%0d %s)", q[i].n, q[i].name);
    $write("\n");
  endfunction

  initial begin
    s = '{1, "one"};
    q.push_back(s);
    s.n = 50;
    q.push_back('{3, "three"});
    show("pushed");
    q[1].name = "drei";
    q[$].n += 30;
    show("members");
    s = '{2, "two"};
    q.insert(1, s);
    show("inserted");
    q.delete(0);
    show("deleted");
    q[1] = '{4, "four"};
    show("element");
    s = q.pop_front();
    $display("popped (%0d %s) left %0d", s.n, s.name, q.size());
  end
endmodule
