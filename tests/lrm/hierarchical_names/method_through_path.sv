// 23.7: a path can end in an object whose method is called; the object is not a scope.
class box;
  int n;
  function void add(int k);
    n += k;
  endfunction
endclass

module leaf;
  int q [$] = '{1, 2};
  string s = "ab";
  box h = new;
endmodule

module top;
  leaf u();
  leaf w();

  initial begin
    #1;
    u.q.push_back(3);
    u.s = {u.s, "cd"};
    u.h.add(5);
    $display("queue %0d %0d", u.q.size(), w.q.size());
    $display("string %0d %0d", u.s.len(), w.s.len());
    $display("object %0d %0d", u.h.n, w.h.n);
  end
endmodule
