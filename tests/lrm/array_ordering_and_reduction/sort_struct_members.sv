// 7.12.2: structures that contain a string, ordered by a string and by a real member.
module top;
  typedef struct {
    int id;
    real r;
    string s;
  } record_t;
  record_t q[$] = '{'{0, 2.5, "c"}, '{1, -1.5, "a"}, '{2, -7.0, "b"}};
  function automatic void show(string label);
    $write("%s:", label);
    foreach (q[i]) $write(" %0d", q[i].id);
    $display;
  endfunction
  initial begin
    q.sort() with (item.s);
    show("sort string");
    q.rsort() with (item.s);
    show("rsort string");
    q.sort() with (item.r);
    show("sort real");
    q.rsort() with (item.r);
    show("rsort real");
  end
endmodule
