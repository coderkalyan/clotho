// A resize adds and removes elements at the back. The elements in front stay in
// place, which the members that are not random show. New elements start with the
// default value, and their random member is randomized.
module top;
  typedef struct {
    rand bit [1:0] x;
    int tag;
  } S;

  class C;
    int n;
    rand S d[];
    rand S q[$];
    constraint c { d.size() == n; q.size() == n; }
  endclass

  C c;
  S s;
  int ok, fails;
  bit [3:0] seen_d[3], seen_q[3];

  task call(int n);
    c.n = n;
    ok = c.randomize();
    $write("ok=%0d d:", ok);
    for (int i = 0; i < c.d.size(); i++) $write(" %0d", c.d[i].tag);
    $write(" q:");
    for (int i = 0; i < c.q.size(); i++) $write(" %0d", c.q[i].tag);
    $write("\n");
  endtask

  initial begin
    c = new;
    c.d = new[2];
    c.d[0].tag = 7;
    c.d[1].tag = 8;
    s.tag = 7;
    c.q.push_back(s);
    s.tag = 8;
    c.q.push_back(s);
    call(3);
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      foreach (seen_d[i]) seen_d[i][c.d[i].x] = 1;
      foreach (seen_q[i]) seen_q[i][c.q[i].x] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen_d[i]) $display("  %0d: d=%b q=%b", i, seen_d[i], seen_q[i]);
    call(1);
    call(3);
  end
endmodule
