// Queue and ordering methods move handles; the interfaces stay where they are.
interface bus;
  int id = 0;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus q[$], r[$];
  virtual bus f[2] = '{a, b};
  virtual bus v;

  function automatic string ids(virtual bus l[$]);
    string s;
    foreach (l[i])
      if (l[i] == null) s = {s, " null"};
      else s = {s, $sformatf(" %0d", l[i].id)};
    return s;
  endfunction

  initial begin
    a.id = 1;
    b.id = 2;
    q.push_back(a);
    q.push_back(b);
    q.push_back(null);
    r = q;
    v = q.pop_front();
    $display("popped %b, left%s", v == a, ids(q));
    $display("copy%s", ids(r));
    r.reverse();
    $display("reversed%s", ids(r));
    v = r[0];
    r[0] = r[2];
    r[2] = v;
    $display("swapped%s", ids(r));
    r.insert(1, b);
    $display("inserted%s", ids(r));
    r.delete(0);
    $display("deleted%s", ids(r));
    q[0].x = 4;
    $display("written %0d %0d", a.x, b.x);
    f.reverse();
    f[0].x = 6;
    $display("fixed array %0d %0d", a.x, b.x);
  end
endmodule
