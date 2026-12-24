// 8.12: a copy made through a handle of a class two levels up has its own copy
// of every property of the object's class, arrays and strings included.
class Base;
  int b;
endclass

class Middle extends Base;
  string m = "middle";
endclass

class Leaf extends Middle;
  int q[$];
  struct { string s; int d[]; } st;
  int lanes[2][$];
  logic [199:0] wide;
endclass

module top;
  Leaf a, c;
  Base from, to;

  function automatic void show(string name, Leaf l);
    $display("%s string: %s", name, l.m);
    $display("%s queue: %0d", name, l.q[0]);
    $display("%s structure: %s %0d", name, l.st.s, l.st.d[1]);
    $display("%s array of queues: %0d", name, l.lanes[1][0]);
    $display("%s vector: %b %b %b", name, l.wide[199], l.wide[100], l.wide[0]);
  endfunction

  initial begin
    a = new;
    a.q.push_back(1);
    a.st.s = "one";
    a.st.d = new[2];
    a.st.d[1] = 2;
    a.lanes[1].push_back(3);
    a.wide[199] = 1'b0;
    a.wide[0] = 1'b1;
    from = a;
    to = new from;
    if ($cast(c, to)) begin
      show("copy", c);
      c.m = "changed";
      c.q[0] = 11;
      c.st.s = "two";
      c.st.d[1] = 12;
      c.lanes[1][0] = 13;
      c.wide = '1;
      show("original", a);
    end
  end
endmodule
